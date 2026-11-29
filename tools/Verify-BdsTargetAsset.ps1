[CmdletBinding(DefaultParameterSetName = 'Verify')]
param(
    [Parameter(Mandatory = $true, ParameterSetName = 'SelfTest')]
    [switch]$SelfTest,

    [Parameter(Mandatory = $true, ParameterSetName = 'Verify')]
    [uri]$CandidateUrl,

    [Parameter(Mandatory = $true, ParameterSetName = 'Verify')]
    [ValidatePattern('^\d+\.\d+\.\d+\.\d+$')]
    [string]$ExpectedVersion,

    [Parameter(Mandatory = $true, ParameterSetName = 'Verify')]
    [ValidateRange(2, 2147483646)]
    [int]$ExpectedProtocol,

    [Parameter(ParameterSetName = 'Verify')]
    [ValidatePattern('^(?:[0-9A-Fa-f]{64})?$')]
    [string]$ExpectedArchiveSha256 = '',

    [Parameter(ParameterSetName = 'Verify')]
    [ValidateRange(0, 209715200)]
    [long]$ExpectedLength = 0
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$script:ArchiveLimit = 200MB
$script:EntryLimit = 12000
$script:ExpandedLimit = 2GB
$script:SingleEntryLimit = 1GB
$script:ReportFields = @(
    'schema_version', 'asset_verified', 'codec_runtime_development_authorized',
    'version', 'protocol', 'official_url', 'archive_filename', 'archive_size',
    'archive_sha256', 'zip_entry_count', 'zip_expanded_bytes', 'exe_size',
    'exe_sha256', 'authenticode_status', 'signer_subject', 'signer_thumbprint',
    'build_id', 'positive_outcome', 'lower_control_outcome',
    'upper_control_outcome', 'outbound_application_packets', 'login_packets_sent'
)

function Throw-SafeFailure {
    param(
        [Parameter(Mandatory = $true)][string]$Stage,
        [Parameter(Mandatory = $true)][string]$Code
    )
    throw [InvalidOperationException]::new("$Stage|$Code")
}

function Get-FullNormalizedPath {
    param([Parameter(Mandatory = $true)][string]$Path)
    return [IO.Path]::GetFullPath($Path).TrimEnd(
        [IO.Path]::DirectorySeparatorChar,
        [IO.Path]::AltDirectorySeparatorChar
    )
}

function Assert-SafeChildPath {
    param(
        [Parameter(Mandatory = $true)][string]$Root,
        [Parameter(Mandatory = $true)][string]$Path
    )
    $rootFull = Get-FullNormalizedPath -Path $Root
    $pathFull = Get-FullNormalizedPath -Path $Path
    $prefix = $rootFull + [IO.Path]::DirectorySeparatorChar
    if (-not $pathFull.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase)) {
        Throw-SafeFailure -Stage 'path' -Code 'outside_root'
    }
    if (Test-Path -LiteralPath $rootFull) {
        $rootItem = Get-Item -LiteralPath $rootFull -Force
        if (($rootItem.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
            Throw-SafeFailure -Stage 'path' -Code 'reparse_point'
        }
    }
    $current = $rootFull
    foreach ($component in $pathFull.Substring($prefix.Length).Split(
        [IO.Path]::DirectorySeparatorChar,
        [StringSplitOptions]::RemoveEmptyEntries
    )) {
        $current = Join-Path $current $component
        if (Test-Path -LiteralPath $current) {
            $item = Get-Item -LiteralPath $current -Force
            if (($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
                Throw-SafeFailure -Stage 'path' -Code 'reparse_point'
            }
        }
    }
    return $pathFull
}

function Assert-NoReparsePoints {
    param(
        [Parameter(Mandatory = $true)][string]$Root,
        [Parameter(Mandatory = $true)][string]$Path
    )
    $safePath = Assert-SafeChildPath -Root $Root -Path $Path
    if (-not (Test-Path -LiteralPath $safePath)) {
        return
    }
    $item = Get-Item -LiteralPath $safePath -Force
    if (($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
        Throw-SafeFailure -Stage 'cleanup' -Code 'reparse_point'
    }
    if ($item.PSIsContainer) {
        foreach ($child in Get-ChildItem -LiteralPath $safePath -Force -Recurse) {
            if (($child.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
                Throw-SafeFailure -Stage 'cleanup' -Code 'reparse_point'
            }
        }
    }
}

function Remove-SafeTree {
    param(
        [Parameter(Mandatory = $true)][string]$Root,
        [Parameter(Mandatory = $true)][string]$Path
    )
    $safePath = Assert-SafeChildPath -Root $Root -Path $Path
    if (Test-Path -LiteralPath $safePath) {
        Assert-NoReparsePoints -Root $Root -Path $safePath
        Remove-Item -LiteralPath $safePath -Recurse -Force
    }
}

function Move-SafeFile {
    param(
        [Parameter(Mandatory = $true)][string]$Root,
        [Parameter(Mandatory = $true)][string]$Source,
        [Parameter(Mandatory = $true)][string]$Destination
    )
    $safeSource = Assert-SafeChildPath -Root $Root -Path $Source
    $safeDestination = Assert-SafeChildPath -Root $Root -Path $Destination
    if ((Get-Item -LiteralPath $safeSource -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) {
        Throw-SafeFailure -Stage 'path' -Code 'reparse_point'
    }
    [IO.File]::Move($safeSource, $safeDestination, $true)
}

function Test-OfficialUrl {
    param(
        [Parameter(Mandatory = $true)][uri]$Url,
        [Parameter(Mandatory = $true)][string]$Version
    )
    if (-not $Url.IsAbsoluteUri -or $Url.Scheme -cne 'https' -or -not $Url.IsDefaultPort) { return $false }
    if ($Url.Host -ine 'www.minecraft.net') { return $false }
    if (-not [string]::IsNullOrEmpty($Url.UserInfo)) { return $false }
    if (-not [string]::IsNullOrEmpty($Url.Query)) { return $false }
    if (-not [string]::IsNullOrEmpty($Url.Fragment)) { return $false }
    $expectedPath = "/bedrockdedicatedserver/bin-win/bedrock-server-$Version.zip"
    return $Url.AbsolutePath -ceq $expectedPath
}

function Assert-OfficialUrl {
    param(
        [Parameter(Mandatory = $true)][uri]$Url,
        [Parameter(Mandatory = $true)][string]$Version
    )
    if (-not (Test-OfficialUrl -Url $Url -Version $Version)) {
        Throw-SafeFailure -Stage 'url' -Code 'not_allowlisted'
    }
}

function Send-AllowlistedRequest {
    param(
        [Parameter(Mandatory = $true)][Net.Http.HttpClient]$Client,
        [Parameter(Mandatory = $true)][uri]$Url,
        [Parameter(Mandatory = $true)][string]$Version,
        [Parameter(Mandatory = $true)][Threading.CancellationToken]$CancellationToken,
        [long]$RangeStart = -1
    )
    $current = $Url
    for ($redirects = 0; $redirects -le 5; $redirects++) {
        Assert-OfficialUrl -Url $current -Version $Version
        $request = [Net.Http.HttpRequestMessage]::new([Net.Http.HttpMethod]::Get, $current)
        try {
            if ($RangeStart -ge 0) {
                $request.Headers.Range = [Net.Http.Headers.RangeHeaderValue]::new($RangeStart, $null)
            }
            $response = $Client.SendAsync(
                $request,
                [Net.Http.HttpCompletionOption]::ResponseHeadersRead,
                $CancellationToken
            ).GetAwaiter().GetResult()
        }
        finally {
            $request.Dispose()
        }

        $status = [int]$response.StatusCode
        if ($status -in @(301, 302, 303, 307, 308)) {
            if ($redirects -eq 5 -or $null -eq $response.Headers.Location) {
                $response.Dispose()
                Throw-SafeFailure -Stage 'download' -Code 'redirect_rejected'
            }
            $location = $response.Headers.Location
            $next = if ($location.IsAbsoluteUri) { $location } else { [uri]::new($current, $location) }
            $response.Dispose()
            Assert-OfficialUrl -Url $next -Version $Version
            $current = $next
            continue
        }
        if ($status -ge 300 -and $status -lt 400) {
            $response.Dispose()
            Throw-SafeFailure -Stage 'download' -Code 'redirect_rejected'
        }
        return [pscustomobject]@{ Response = $response; FinalUrl = $current }
    }
    Throw-SafeFailure -Stage 'download' -Code 'redirect_rejected'
}

function Get-FileDigest {
    param([Parameter(Mandatory = $true)][string]$Path)
    $file = Get-Item -LiteralPath $Path
    $hash = (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
    return [pscustomobject]@{ Length = [long]$file.Length; Sha256 = $hash }
}

function Test-ArchiveDigest {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [long]$RequiredLength,
        [string]$RequiredSha256
    )
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) { return $false }
    $digest = Get-FileDigest -Path $Path
    if ($digest.Length -le 0 -or $digest.Length -gt $script:ArchiveLimit) { return $false }
    if ($RequiredLength -gt 0 -and $digest.Length -ne $RequiredLength) { return $false }
    if ($RequiredSha256 -and $digest.Sha256 -ine $RequiredSha256) { return $false }
    return $true
}

function ConvertFrom-BdsStartupLine {
    param([AllowEmptyString()][string]$Line)

    if ($null -eq $Line) { return $null }
    $plain = [regex]::Replace($Line, "`e(?:[@-Z\\-_]|\[[0-?]*[ -/]*[@-~])", '')
    $prefix = '^(?:\[\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}(?::\d+)? INFO\]\s*|\[\d{2}:\d{2}:\d{2}(?::\d+)?\]\s+(?:\[?INFO\]?\s*)|INFO\s+)?(?:\[Server\]\s*)?'

    $version = [regex]::Match(
        $plain,
        $prefix + 'Version:\s*(?<value>\d+\.\d+\.\d+\.\d+)(?:\s*\(ProtocolVersion\s+\d+\))?(?:\s+with\s+LeviLamina-\d+\.\d+\.\d+)?\s*$'
    )
    if ($version.Success) {
        return [pscustomobject]@{ Kind = 'Version'; Value = $version.Groups['value'].Value }
    }

    $build = [regex]::Match($plain, $prefix + 'Build I[D]:\s*(?<value>\d+)\s*$')
    if ($build.Success) {
        return [pscustomobject]@{ Kind = 'BuildId'; Value = $build.Groups['value'].Value }
    }

    if ([regex]::IsMatch(
        $plain,
        $prefix + 'Server started(?:\s+in\s+\(\d+(?:\.\d+)?s\))?(?:!|\.)\s*(?:[^\r\n\x00-\x08\x0b\x0c\x0e-\x1f]*)$'
    )) {
        return [pscustomobject]@{ Kind = 'Started'; Value = $null }
    }
    return $null
}

function Add-BdsStartupEvidence {
    param(
        [Parameter(Mandatory = $true)][hashtable]$State,
        [AllowEmptyString()][string]$Line,
        [Parameter(Mandatory = $true)][string]$ExpectedVersion
    )
    $evidence = ConvertFrom-BdsStartupLine -Line $Line
    if ($null -eq $evidence) {
        if ($Line.Contains('Version:') -or $Line.Contains('Build ID:') -or
            $Line.Contains('Server started')) {
            Throw-SafeFailure -Stage 'startup' -Code 'malformed_line'
        }
        return
    }
    switch ($evidence.Kind) {
        'Version' {
            if ($State.VersionCount -ne 0 -or $evidence.Value -cne $ExpectedVersion) {
                Throw-SafeFailure -Stage 'startup' -Code 'version_mismatch'
            }
            $State.VersionCount++
        }
        'BuildId' {
            if ($State.BuildCount -ne 0) { Throw-SafeFailure -Stage 'startup' -Code 'required_lines' }
            $State.BuildCount++
            $State.BuildId = $evidence.Value
        }
        'Started' {
            if ($State.StartedCount -ne 0) { Throw-SafeFailure -Stage 'startup' -Code 'required_lines' }
            $State.StartedCount++
        }
    }
}

function Receive-BdsProcessEvents {
    param(
        [Parameter(Mandatory = $true)][string]$OutputSourceIdentifier,
        [Parameter(Mandatory = $true)][string]$ErrorSourceIdentifier,
        [Parameter(Mandatory = $true)][hashtable]$State,
        [Parameter(Mandatory = $true)][string]$ExpectedVersion,
        [switch]$ParseStartupEvidence
    )
    foreach ($source in @($OutputSourceIdentifier, $ErrorSourceIdentifier)) {
        foreach ($queuedEvent in @(Get-Event -SourceIdentifier $source -ErrorAction SilentlyContinue)) {
            try {
                $data = $queuedEvent.SourceEventArgs.Data
                if ($null -eq $data) {
                    if ($source -ceq $OutputSourceIdentifier) { $State.StdoutClosed = $true }
                    else { $State.StderrClosed = $true }
                }
                elseif ($ParseStartupEvidence) {
                    Add-BdsStartupEvidence -State $State -Line $data -ExpectedVersion $ExpectedVersion
                }
            }
            finally {
                Remove-Event -EventIdentifier $queuedEvent.EventIdentifier -ErrorAction SilentlyContinue
            }
        }
    }
}

function Receive-ArchiveBody {
    param(
        [Parameter(Mandatory = $true)][Net.Http.HttpResponseMessage]$Response,
        [Parameter(Mandatory = $true)][string]$PartialPath,
        [Parameter(Mandatory = $true)][long]$StartingLength,
        [Parameter(Mandatory = $true)][Threading.CancellationToken]$CancellationToken,
        [long]$RequiredLength
    )
    if (-not $Response.IsSuccessStatusCode) {
        Throw-SafeFailure -Stage 'download' -Code 'http_failure'
    }
    $contentLength = $Response.Content.Headers.ContentLength
    if ($null -ne $contentLength -and ($StartingLength + [long]$contentLength) -gt $script:ArchiveLimit) {
        Throw-SafeFailure -Stage 'download' -Code 'archive_too_large'
    }
    if ($RequiredLength -gt 0 -and $null -ne $contentLength -and
        ($StartingLength + [long]$contentLength) -gt $RequiredLength) {
        Throw-SafeFailure -Stage 'download' -Code 'length_mismatch'
    }
    $mode = if ($StartingLength -gt 0) { [IO.FileMode]::Append } else { [IO.FileMode]::CreateNew }
    $fileStream = [IO.FileStream]::new(
        $PartialPath, $mode, [IO.FileAccess]::Write, [IO.FileShare]::None, 1MB,
        [IO.FileOptions]::SequentialScan
    )
    try {
        $stream = $Response.Content.ReadAsStreamAsync($CancellationToken).GetAwaiter().GetResult()
        try {
            $buffer = [byte[]]::new(1MB)
            $total = $StartingLength
            while (($read = $stream.ReadAsync($buffer, 0, $buffer.Length, $CancellationToken).GetAwaiter().GetResult()) -gt 0) {
                $total += $read
                if ($total -gt $script:ArchiveLimit) {
                    Throw-SafeFailure -Stage 'download' -Code 'archive_too_large'
                }
                if ($RequiredLength -gt 0 -and $total -gt $RequiredLength) {
                    Throw-SafeFailure -Stage 'download' -Code 'length_mismatch'
                }
                $fileStream.Write($buffer, 0, $read)
            }
            $fileStream.Flush($true)
        }
        finally {
            $stream.Dispose()
        }
    }
    finally {
        $fileStream.Dispose()
    }
}

function Download-VerifiedArchive {
    param(
        [Parameter(Mandatory = $true)][uri]$Url,
        [Parameter(Mandatory = $true)][string]$Version,
        [Parameter(Mandatory = $true)][string]$PartialPath,
        [Parameter(Mandatory = $true)][string]$CachePath,
        [Parameter(Mandatory = $true)][string]$SafeRoot,
        [long]$RequiredLength,
        [string]$RequiredSha256
    )
    $overall = [Threading.CancellationTokenSource]::new([TimeSpan]::FromMinutes(15))
    $mutexBytes = [Security.Cryptography.SHA256]::HashData([Text.Encoding]::UTF8.GetBytes(
        (Get-FullNormalizedPath -Path $CachePath).ToUpperInvariant()
    ))
    $mutexName = 'Local\MagicStarBackendAsset-' + [Convert]::ToHexString($mutexBytes)
    $mutex = [Threading.Mutex]::new($false, $mutexName)
    $mutexHeld = $false
    $client = $null
    try {
        try {
            $waitResult = [Threading.WaitHandle]::WaitAny(
                [Threading.WaitHandle[]]@($mutex, $overall.Token.WaitHandle)
            )
            if ($waitResult -ne 0) { Throw-SafeFailure -Stage 'download' -Code 'timeout' }
            $mutexHeld = $true
        }
        catch [Threading.AbandonedMutexException] { $mutexHeld = $true }

        if (Test-ArchiveDigest -Path $CachePath -RequiredLength $RequiredLength -RequiredSha256 $RequiredSha256) {
            return [pscustomobject]@{ Path = $CachePath; OfficialUrl = $Url.AbsoluteUri }
        }
        if (Test-Path -LiteralPath $CachePath) {
            Remove-SafeTree -Root $SafeRoot -Path $CachePath
        }
        if (Test-Path -LiteralPath $PartialPath) {
            $partialLength = [long](Get-Item -LiteralPath $PartialPath -Force).Length
            if ($partialLength -gt $script:ArchiveLimit -or
                ($RequiredLength -gt 0 -and $partialLength -gt $RequiredLength)) {
                Remove-SafeTree -Root $SafeRoot -Path $PartialPath
            }
            elseif (($RequiredLength -gt 0 -or $RequiredSha256) -and
                (Test-ArchiveDigest -Path $PartialPath -RequiredLength $RequiredLength -RequiredSha256 $RequiredSha256)) {
                Move-SafeFile -Root $SafeRoot -Source $PartialPath -Destination $CachePath
                return [pscustomobject]@{ Path = $CachePath; OfficialUrl = $Url.AbsoluteUri }
            }
            elseif ($RequiredLength -gt 0 -and $partialLength -eq $RequiredLength) {
                Remove-SafeTree -Root $SafeRoot -Path $PartialPath
            }
        }

        $handler = [Net.Http.SocketsHttpHandler]::new()
        $handler.AllowAutoRedirect = $false
        $handler.ConnectTimeout = [TimeSpan]::FromSeconds(15)
        $client = [Net.Http.HttpClient]::new($handler, $true)
        $client.Timeout = [Threading.Timeout]::InfiniteTimeSpan
        for ($attempt = 1; $attempt -le 3; $attempt++) {
            try {
                $start = if (Test-Path -LiteralPath $PartialPath -PathType Leaf) {
                    [long](Get-Item -LiteralPath $PartialPath).Length
                } else { 0L }
                if ($start -gt $script:ArchiveLimit -or
                    ($RequiredLength -gt 0 -and $start -gt $RequiredLength)) {
                    Remove-SafeTree -Root $SafeRoot -Path $PartialPath
                    $start = 0L
                }

                $sent = Send-AllowlistedRequest -Client $client -Url $Url -Version $Version `
                    -CancellationToken $overall.Token -RangeStart $(if ($start -gt 0) { $start } else { -1 })
                $response = $sent.Response
                try {
                    if ($start -gt 0) {
                        $range = $response.Content.Headers.ContentRange
                        $validRange = [int]$response.StatusCode -eq 206 -and $null -ne $range -and
                            $range.Unit -ceq 'bytes' -and $range.From -eq $start -and
                            $null -ne $range.To -and $null -ne $range.Length -and
                            $range.To -ge $range.From -and $range.To -lt $range.Length -and
                            $range.Length -le $script:ArchiveLimit -and
                            $null -ne $response.Content.Headers.ContentLength -and
                            $response.Content.Headers.ContentLength -eq ($range.To - $range.From + 1) -and
                            ($RequiredLength -eq 0 -or $range.Length -eq $RequiredLength)
                        if (-not $validRange) {
                            $response.Dispose()
                            $response = $null
                            Remove-SafeTree -Root $SafeRoot -Path $PartialPath
                            $start = 0L
                            $sent = Send-AllowlistedRequest -Client $client -Url $Url -Version $Version `
                                -CancellationToken $overall.Token
                            $response = $sent.Response
                        }
                    }
                    if ($start -eq 0 -and [int]$response.StatusCode -ne 200) {
                        Throw-SafeFailure -Stage 'download' -Code 'http_failure'
                    }
                    Receive-ArchiveBody -Response $response -PartialPath $PartialPath `
                        -StartingLength $start -CancellationToken $overall.Token `
                        -RequiredLength $RequiredLength
                    $finalUrl = $sent.FinalUrl.AbsoluteUri
                }
                finally {
                    if ($null -ne $response) { $response.Dispose() }
                }

                if (-not (Test-ArchiveDigest -Path $PartialPath -RequiredLength $RequiredLength -RequiredSha256 $RequiredSha256)) {
                    if ($RequiredLength -gt 0 -and
                        (Get-Item -LiteralPath $PartialPath -Force).Length -ge $RequiredLength) {
                        Remove-SafeTree -Root $SafeRoot -Path $PartialPath
                    }
                    Throw-SafeFailure -Stage 'download' -Code 'digest_mismatch'
                }
                Move-SafeFile -Root $SafeRoot -Source $PartialPath -Destination $CachePath
                return [pscustomobject]@{ Path = $CachePath; OfficialUrl = $finalUrl }
            }
            catch {
                $baseException = $_.Exception.GetBaseException()
                if ($overall.IsCancellationRequested -or $baseException -is [OperationCanceledException]) {
                    Throw-SafeFailure -Stage 'download' -Code 'timeout'
                }
                if ($attempt -eq 3) {
                    if ($_.Exception.Message -match '^[a-z]+\|[a-z_]+$') { throw }
                    Throw-SafeFailure -Stage 'download' -Code 'transport_failed'
                }
                Start-Sleep -Milliseconds (250 * $attempt)
            }
        }
    }
    finally {
        if ($null -ne $client) { $client.Dispose() }
        if ($mutexHeld) { try { $mutex.ReleaseMutex() } catch { } }
        $mutex.Dispose()
        $overall.Dispose()
    }
    Throw-SafeFailure -Stage 'download' -Code 'retry_exhausted'
}

function Test-ZipEntryName {
    param([AllowEmptyString()][string]$Name)
    if ([string]::IsNullOrWhiteSpace($Name) -or $Name.IndexOf([char]0) -ge 0) { return $false }
    $normalized = $Name.Replace('\', '/')
    if ($normalized.StartsWith('/') -or [IO.Path]::IsPathRooted($Name) -or $normalized.Contains(':')) { return $false }
    $trimmed = $normalized.TrimEnd('/')
    if ([string]::IsNullOrWhiteSpace($trimmed)) { return $false }
    $parts = $trimmed.Split('/')
    foreach ($part in $parts) {
        if ([string]::IsNullOrWhiteSpace($part) -or $part -eq '.' -or $part -eq '..') { return $false }
        if ($part.EndsWith('.') -or $part.EndsWith(' ') -or $part -match '[\x00-\x1f]') { return $false }
        $baseName = $part.Split('.')[0]
        if ($baseName -match '^(?i:CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])$') { return $false }
    }
    return $true
}

function Inspect-ZipArchive {
    param([Parameter(Mandatory = $true)][string]$ArchivePath)
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive = [IO.Compression.ZipFile]::OpenRead($ArchivePath)
    try {
        $names = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
        [long]$expanded = 0
        $count = 0
        $rootExeCount = 0
        $rootPropertiesCount = 0
        foreach ($entry in $archive.Entries) {
            $count++
            if ($count -gt $script:EntryLimit) { Throw-SafeFailure -Stage 'zip' -Code 'too_many_entries' }
            if (-not (Test-ZipEntryName -Name $entry.FullName)) { Throw-SafeFailure -Stage 'zip' -Code 'unsafe_name' }
            $normalized = $entry.FullName.Replace('\', '/').TrimEnd('/')
            if (-not $names.Add($normalized)) { Throw-SafeFailure -Stage 'zip' -Code 'duplicate_name' }
            if ([long]$entry.Length -gt $script:SingleEntryLimit) { Throw-SafeFailure -Stage 'zip' -Code 'entry_too_large' }
            $expanded += [long]$entry.Length
            if ($expanded -gt $script:ExpandedLimit) { Throw-SafeFailure -Stage 'zip' -Code 'expanded_too_large' }

            $external = [uint32]([int64]$entry.ExternalAttributes -band 0xFFFFFFFFL)
            $unixMode = ($external -shr 16) -band 0xFFFF
            $unixType = $unixMode -band 0xF000
            $dosAttributes = $external -band 0xFFFF
            if ($unixType -eq 0xA000 -or ($dosAttributes -band 0x0400) -ne 0) {
                Throw-SafeFailure -Stage 'zip' -Code 'link_entry'
            }
            $isDirectory = $entry.FullName.EndsWith('/') -or $entry.FullName.EndsWith('\')
            if (-not $isDirectory -and $normalized -ieq 'bedrock_server.exe') { $rootExeCount++ }
            if (-not $isDirectory -and $normalized -ieq 'server.properties') { $rootPropertiesCount++ }
        }
        if ($rootExeCount -ne 1 -or $rootPropertiesCount -ne 1) {
            Throw-SafeFailure -Stage 'zip' -Code 'required_root_files'
        }
        return [pscustomobject]@{ EntryCount = $count; ExpandedBytes = $expanded }
    }
    finally {
        $archive.Dispose()
    }
}

function Assert-ReportFields {
    param([Parameter(Mandatory = $true)][object]$Report)
    $actual = @($Report.PSObject.Properties.Name)
    if ($actual.Count -ne $script:ReportFields.Count) {
        Throw-SafeFailure -Stage 'report' -Code 'field_allowlist'
    }
    foreach ($name in $actual) {
        if ($name -cnotin $script:ReportFields) {
            Throw-SafeFailure -Stage 'report' -Code 'field_allowlist'
        }
    }
    foreach ($name in $script:ReportFields) {
        if ($name -cnotin $actual) {
            Throw-SafeFailure -Stage 'report' -Code 'field_allowlist'
        }
    }
}

function New-TestZip {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][object]$Entries
    )
    $stream = [IO.File]::Open($Path, [IO.FileMode]::CreateNew, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
    try {
        $zip = [IO.Compression.ZipArchive]::new($stream, [IO.Compression.ZipArchiveMode]::Create, $false)
        try {
            $entryItems = if ($Entries -is [Collections.IDictionary]) {
                @($Entries.GetEnumerator() | ForEach-Object {
                    [pscustomobject]@{ Name = [string]$_.Key; Content = [string]$_.Value }
                })
            }
            else { @($Entries) }
            foreach ($item in $entryItems) {
                $name = [string]$item.Name
                $entry = $zip.CreateEntry($name)
                $entryStream = $entry.Open()
                try {
                    $bytes = [Text.Encoding]::UTF8.GetBytes([string]$item.Content)
                    $entryStream.Write($bytes, 0, $bytes.Length)
                }
                finally { $entryStream.Dispose() }
            }
        }
        finally { $zip.Dispose() }
    }
    finally { $stream.Dispose() }
}

function Invoke-SelfTest {
    param([Parameter(Mandatory = $true)][string]$SafeRoot)
    Add-Type -AssemblyName System.IO.Compression
    $testRoot = Join-Path $SafeRoot ("selftest-" + [guid]::NewGuid().ToString('N'))
    [IO.Directory]::CreateDirectory($testRoot) | Out-Null
    try {
        $version = '1.2.3.4'
        $valid = [uri]"https://www.minecraft.net/bedrockdedicatedserver/bin-win/bedrock-server-$version.zip"
        if (-not (Test-OfficialUrl -Url $valid -Version $version)) { Throw-SafeFailure -Stage 'selftest' -Code 'url_accept' }
        $rejected = @(
            "http://www.minecraft.net/bedrockdedicatedserver/bin-win/bedrock-server-$version.zip",
            "https://minecraft.net/bedrockdedicatedserver/bin-win/bedrock-server-$version.zip",
            "https://example%40example.invalid@www.minecraft.net/bedrockdedicatedserver/bin-win/bedrock-server-$version.zip",
            "https://www.minecraft.net/bedrockdedicatedserver/bin-win/bedrock-server-$version.zip?x=1",
            "https://www.minecraft.net/bedrockdedicatedserver/bin-win/bedrock-server-$version.zip#x",
            "https://www.minecraft.net/bedrockdedicatedserver/bin-win/bedrock-server-9.9.9.9.zip"
        )
        foreach ($candidate in $rejected) {
            if (Test-OfficialUrl -Url ([uri]$candidate) -Version $version) {
                Throw-SafeFailure -Stage 'selftest' -Code 'url_reject'
            }
        }

        $parserCases = @(
            [pscustomobject]@{
                Line = "`e[32mVersion: 1.26.20.5(ProtocolVersion 944) with LeviLamina-26.20.0`e[0m"
                Kind = 'Version'; Value = '1.26.20.5'
            },
            [pscustomobject]@{ Line = 'Build ID: 43875355'; Kind = 'BuildId'; Value = '43875355' },
            [pscustomobject]@{ Line = 'Server started in (2.6s)! ready'; Kind = 'Started'; Value = $null },
            [pscustomobject]@{
                Line = '[2026-08-07 12:34:56:123 INFO] [Server] Version: 1.26.20.5'
                Kind = 'Version'; Value = '1.26.20.5'
            },
            [pscustomobject]@{ Line = 'INFO [Server] Build ID: 43875355'; Kind = 'BuildId'; Value = '43875355' },
            [pscustomobject]@{ Line = '[12:34:56] INFO [Server] Server started.'; Kind = 'Started'; Value = $null }
        )
        foreach ($case in $parserCases) {
            $parsed = ConvertFrom-BdsStartupLine -Line $case.Line
            if ($null -eq $parsed -or $parsed.Kind -cne $case.Kind -or $parsed.Value -cne $case.Value) {
                Throw-SafeFailure -Stage 'selftest' -Code 'parser_accept'
            }
        }
        foreach ($line in @(
            'unrelated startup text',
            'prefix Version: 1.26.20.5',
            'Version: 1.26.20.5 and 9.9.9.9',
            'Build ID: 43875355 trailing',
            'Server started in (soon)!',
            '[DEBUG] [Server] Version: 1.26.20.5'
        )) {
            if ($null -ne (ConvertFrom-BdsStartupLine -Line $line)) {
                Throw-SafeFailure -Stage 'selftest' -Code 'parser_reject'
            }
        }
        $aggregate = @{
            VersionCount = 0; BuildCount = 0; StartedCount = 0; BuildId = $null
            StdoutClosed = $false; StderrClosed = $false
        }
        Add-BdsStartupEvidence -State $aggregate -Line 'Version: 1.26.20.5' -ExpectedVersion '1.26.20.5'
        Add-BdsStartupEvidence -State $aggregate -Line 'Build ID: 43875355' -ExpectedVersion '1.26.20.5'
        Add-BdsStartupEvidence -State $aggregate -Line 'Server started in (2.6s)!' -ExpectedVersion '1.26.20.5'
        if ($aggregate.VersionCount -ne 1 -or $aggregate.BuildCount -ne 1 -or
            $aggregate.StartedCount -ne 1 -or $aggregate.BuildId -cne '43875355') {
            Throw-SafeFailure -Stage 'selftest' -Code 'parser_aggregate'
        }
        $duplicateRejected = $false
        try {
            Add-BdsStartupEvidence -State $aggregate -Line 'Build ID: 43875355' -ExpectedVersion '1.26.20.5'
        }
        catch { $duplicateRejected = $true }
        if (-not $duplicateRejected) { Throw-SafeFailure -Stage 'selftest' -Code 'parser_duplicate' }
        $malformedRejected = $false
        try {
            Add-BdsStartupEvidence -State $aggregate -Line 'Build ID: 43875355 trailing' `
                -ExpectedVersion '1.26.20.5'
        }
        catch { $malformedRejected = $true }
        if (-not $malformedRejected) { Throw-SafeFailure -Stage 'selftest' -Code 'parser_malformed' }

        $safeZip = Join-Path $testRoot 'safe.zip'
        New-TestZip -Path $safeZip -Entries ([ordered]@{
            'bedrock_server.exe' = 'test'
            'server.properties' = 'test'
            'definitions/example.json' = '{}'
        })
        $inspection = Inspect-ZipArchive -ArchivePath $safeZip
        if ($inspection.EntryCount -ne 3 -or $inspection.ExpandedBytes -le 0) {
            Throw-SafeFailure -Stage 'selftest' -Code 'zip_accept'
        }

        $traversalZip = Join-Path $testRoot 'traversal.zip'
        New-TestZip -Path $traversalZip -Entries ([ordered]@{
            'bedrock_server.exe' = 'test'
            'server.properties' = 'test'
            '../escape.txt' = 'bad'
        })
        $rejectedTraversal = $false
        try { $null = Inspect-ZipArchive -ArchivePath $traversalZip } catch { $rejectedTraversal = $true }
        if (-not $rejectedTraversal) { Throw-SafeFailure -Stage 'selftest' -Code 'zip_traversal' }

        $duplicateZip = Join-Path $testRoot 'duplicate.zip'
        New-TestZip -Path $duplicateZip -Entries @(
            [pscustomobject]@{ Name = 'bedrock_server.exe'; Content = 'test' }
            [pscustomobject]@{ Name = 'server.properties'; Content = 'test' }
            [pscustomobject]@{ Name = 'Data/value.txt'; Content = 'one' }
            [pscustomobject]@{ Name = 'data/VALUE.txt'; Content = 'two' }
        )
        $rejectedDuplicate = $false
        try { $null = Inspect-ZipArchive -ArchivePath $duplicateZip } catch { $rejectedDuplicate = $true }
        if (-not $rejectedDuplicate) { Throw-SafeFailure -Stage 'selftest' -Code 'zip_duplicate' }

        $cacheDir = Join-Path $testRoot 'cache'
        [IO.Directory]::CreateDirectory($cacheDir) | Out-Null
        $promotionVersion = '1.2.3.4'
        $promotionPath = Join-Path $cacheDir "bedrock-server-$promotionVersion.zip"
        $promotionPartial = $promotionPath + '.partial'
        [IO.File]::WriteAllBytes($promotionPartial, [Text.Encoding]::UTF8.GetBytes('complete partial'))
        $promotionDigest = Get-FileDigest -Path $promotionPartial
        $promoted = Download-VerifiedArchive -Url $valid -Version $promotionVersion `
            -PartialPath $promotionPartial -CachePath $promotionPath -SafeRoot $SafeRoot `
            -RequiredLength $promotionDigest.Length -RequiredSha256 $promotionDigest.Sha256
        if ($promoted.Path -cne $promotionPath -or -not (Test-Path -LiteralPath $promotionPath) -or
            (Test-Path -LiteralPath $promotionPartial)) {
            Throw-SafeFailure -Stage 'selftest' -Code 'partial_promotion'
        }

        $sample = [ordered]@{}
        foreach ($field in $script:ReportFields) { $sample[$field] = $null }
        Assert-ReportFields -Report ([pscustomobject]$sample)
        $badSample = [ordered]@{}
        foreach ($field in $script:ReportFields) { $badSample[$field] = $null }
        $badSample['local_path'] = 'forbidden'
        $rejectedReport = $false
        try { Assert-ReportFields -Report ([pscustomobject]$badSample) } catch { $rejectedReport = $true }
        if (-not $rejectedReport) { Throw-SafeFailure -Stage 'selftest' -Code 'report_allowlist' }

        $null = Assert-SafeChildPath -Root $SafeRoot -Path $testRoot
        $outsideRejected = $false
        try { $null = Assert-SafeChildPath -Root $SafeRoot -Path ((Get-FullNormalizedPath $SafeRoot) + '-outside') } catch { $outsideRejected = $true }
        if (-not $outsideRejected) { Throw-SafeFailure -Stage 'selftest' -Code 'path_boundary' }
    }
    finally {
        Remove-SafeTree -Root $SafeRoot -Path $testRoot
    }
    Write-Output 'asset verifier self-test passed'
}

function Get-RandomHighUdpReservation {
    for ($attempt = 0; $attempt -lt 32; $attempt++) {
        $udp = [Net.Sockets.UdpClient]::new([Net.Sockets.AddressFamily]::InterNetwork)
        try {
            $udp.Client.Bind([Net.IPEndPoint]::new([Net.IPAddress]::Loopback, 0))
            $port = ([Net.IPEndPoint]$udp.Client.LocalEndPoint).Port
            if ($port -ge 49152) {
                return [pscustomobject]@{ Client = $udp; Port = $port }
            }
        }
        catch { }
        $udp.Dispose()
    }
    Throw-SafeFailure -Stage 'startup' -Code 'port_unavailable'
}

function Invoke-AssetProbe {
    param(
        [Parameter(Mandatory = $true)][string]$ProbePath,
        [Parameter(Mandatory = $true)][int]$Port,
        [Parameter(Mandatory = $true)][int]$Protocol,
        [Parameter(Mandatory = $true)][string]$ExpectedOutcome,
        [Parameter(Mandatory = $true)]
        [ValidateSet('positive', 'lower', 'upper')]
        [string]$Control
    )
    $psi = [Diagnostics.ProcessStartInfo]::new()
    $psi.FileName = $ProbePath
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $psi.ArgumentList.Add('--address')
    $psi.ArgumentList.Add("127.0.0.1:$Port")
    $psi.ArgumentList.Add('--protocol')
    $psi.ArgumentList.Add([string]$Protocol)
    $psi.ArgumentList.Add('--timeout')
    $psi.ArgumentList.Add('8s')
    $process = [Diagnostics.Process]::new()
    $process.StartInfo = $psi
    $stdoutTask = $null
    $stderrTask = $null
    $stderrRaw = ''
    $started = $false
    try {
        if (-not $process.Start()) { Throw-SafeFailure -Stage 'probe' -Code 'start_failed' }
        $started = $true
        $stdoutTask = $process.StandardOutput.ReadToEndAsync()
        $stderrTask = $process.StandardError.ReadToEndAsync()
        if (-not $process.WaitForExit(15000)) {
            $process.Kill($true)
            if (-not $process.WaitForExit(5000)) {
                Throw-SafeFailure -Stage 'cleanup' -Code 'process_not_exited'
            }
            $raw = $stdoutTask.GetAwaiter().GetResult()
            $stderrRaw = $stderrTask.GetAwaiter().GetResult()
            Throw-SafeFailure -Stage 'probe' -Code 'timeout'
        }
        $raw = $stdoutTask.GetAwaiter().GetResult()
        $stderrRaw = $stderrTask.GetAwaiter().GetResult()
        if ($process.ExitCode -ne 0) {
            $failure = $stderrRaw.Trim()
            $allowedFailures = @(
                'probe_failed', 'response_packet_count', 'response_header', 'response_subclient',
                'network_settings_size', 'play_status_size', 'play_status_value',
                'extra_after_mismatch', 'unexpected_packet'
            )
            if ($failure -cnotin $allowedFailures) { $failure = 'failed' }
            Throw-SafeFailure -Stage 'probe' -Code ($Control + '_' + $failure)
        }
    }
    finally {
        if ($started -and -not $process.HasExited) {
            try {
                $process.Kill($true)
                $null = $process.WaitForExit(5000)
            }
            catch { }
        }
        if ($started -and $process.HasExited) {
            if ($null -ne $stdoutTask) { $null = $stdoutTask.GetAwaiter().GetResult() }
            if ($null -ne $stderrTask) { $null = $stderrTask.GetAwaiter().GetResult() }
        }
        $process.Dispose()
    }

    try { $document = [Text.Json.JsonDocument]::Parse($raw) }
    catch { Throw-SafeFailure -Stage 'probe' -Code 'invalid_json' }
    try {
        if ($document.RootElement.ValueKind -ne [Text.Json.JsonValueKind]::Object) {
            Throw-SafeFailure -Stage 'probe' -Code 'invalid_json'
        }
        $properties = @{}
        foreach ($property in $document.RootElement.EnumerateObject()) {
            if ($properties.ContainsKey($property.Name)) { Throw-SafeFailure -Stage 'probe' -Code 'duplicate_field' }
            $properties[$property.Name] = $property.Value.Clone()
        }
        $allowed = @('protocol', 'outcome', 'outbound_application_packets', 'login_packets_sent')
        if ($ExpectedOutcome -eq 'version_mismatch') { $allowed += 'play_status' }
        if ($properties.Count -ne $allowed.Count) { Throw-SafeFailure -Stage 'probe' -Code 'field_allowlist' }
        foreach ($name in $properties.Keys) {
            if ($name -cnotin $allowed) { Throw-SafeFailure -Stage 'probe' -Code 'field_allowlist' }
        }
        foreach ($name in $allowed) {
            if (-not $properties.ContainsKey($name)) { Throw-SafeFailure -Stage 'probe' -Code 'missing_field' }
        }

        [int]$jsonProtocol = 0
        [int]$outbound = 0
        [int]$login = 0
        if (-not $properties['protocol'].TryGetInt32([ref]$jsonProtocol) -or $jsonProtocol -ne $Protocol) {
            Throw-SafeFailure -Stage 'probe' -Code 'protocol_mismatch'
        }
        if ($properties['outcome'].ValueKind -ne [Text.Json.JsonValueKind]::String -or
            $properties['outcome'].GetString() -cne $ExpectedOutcome) {
            Throw-SafeFailure -Stage 'probe' -Code 'outcome_mismatch'
        }
        if (-not $properties['outbound_application_packets'].TryGetInt32([ref]$outbound) -or $outbound -ne 1 -or
            -not $properties['login_packets_sent'].TryGetInt32([ref]$login) -or $login -ne 0) {
            Throw-SafeFailure -Stage 'probe' -Code 'packet_invariant'
        }
        if ($ExpectedOutcome -eq 'version_mismatch') {
            [int]$status = 0
            if (-not $properties['play_status'].TryGetInt32([ref]$status) -or $status -notin @(1, 2)) {
                Throw-SafeFailure -Stage 'probe' -Code 'status_mismatch'
            }
        }
        return $ExpectedOutcome
    }
    finally { $document.Dispose() }
}

function Invoke-Verification {
    param(
        [Parameter(Mandatory = $true)][string]$RepoRoot,
        [Parameter(Mandatory = $true)][string]$SafeRoot,
        [Parameter(Mandatory = $true)][uri]$Url,
        [Parameter(Mandatory = $true)][string]$Version,
        [Parameter(Mandatory = $true)][int]$Protocol,
        [long]$RequiredLength,
        [string]$RequiredSha256
    )
    Assert-OfficialUrl -Url $Url -Version $Version
    $cacheDir = Assert-SafeChildPath -Root $SafeRoot -Path (Join-Path $SafeRoot 'cache')
    $reportsDir = Assert-SafeChildPath -Root $SafeRoot -Path (Join-Path $SafeRoot 'reports')
    $runParent = Assert-SafeChildPath -Root $SafeRoot -Path (Join-Path $SafeRoot 'runs')
    foreach ($directory in @($cacheDir, $reportsDir, $runParent)) {
        [IO.Directory]::CreateDirectory($directory) | Out-Null
    }
    $staging = Assert-SafeChildPath -Root $SafeRoot -Path (Join-Path $SafeRoot ("staging-" + [guid]::NewGuid().ToString('N')))
    $runDir = Assert-SafeChildPath -Root $SafeRoot -Path (Join-Path $runParent ([guid]::NewGuid().ToString('N')))
    [IO.Directory]::CreateDirectory($staging) | Out-Null
    $archiveName = "bedrock-server-$Version.zip"
    $archivePath = Assert-SafeChildPath -Root $SafeRoot -Path (Join-Path $cacheDir $archiveName)
    $partialPath = Assert-SafeChildPath -Root $SafeRoot -Path ($archivePath + '.partial')
    $probePath = Assert-SafeChildPath -Root $SafeRoot -Path (Join-Path $staging 'assetcheck.exe')
    $reportPath = Assert-SafeChildPath -Root $SafeRoot -Path (Join-Path $reportsDir "$Version.json")

    $process = $null
    $outputSubscription = $null
    $errorSubscription = $null
    $outputSourceIdentifier = 'MagicStarBackendStdout-' + [guid]::NewGuid().ToString('N')
    $errorSourceIdentifier = 'MagicStarBackendStderr-' + [guid]::NewGuid().ToString('N')
    $startupState = @{
        VersionCount = 0; BuildCount = 0; StartedCount = 0; BuildId = $null
        StdoutClosed = $false; StderrClosed = $false
    }
    $serverStarted = $false
    $portReservation = $null
    $v6Reservation = $null
    $cleanupFailed = $false
    $operationError = $null
    $result = $null
    try {
        $download = Download-VerifiedArchive -Url $Url -Version $Version -PartialPath $partialPath `
            -CachePath $archivePath -SafeRoot $SafeRoot -RequiredLength $RequiredLength `
            -RequiredSha256 $RequiredSha256
        $archiveDigest = Get-FileDigest -Path $download.Path
        $zipInfo = Inspect-ZipArchive -ArchivePath $download.Path
        [IO.Directory]::CreateDirectory($runDir) | Out-Null
        [IO.Compression.ZipFile]::ExtractToDirectory($download.Path, $runDir, $false)

        $exePath = Assert-SafeChildPath -Root $SafeRoot -Path (Join-Path $runDir 'bedrock_server.exe')
        if (-not (Test-Path -LiteralPath $exePath -PathType Leaf)) { Throw-SafeFailure -Stage 'signature' -Code 'exe_missing' }
        $exeDigest = Get-FileDigest -Path $exePath
        $signature = Get-AuthenticodeSignature -LiteralPath $exePath
        if ($signature.Status -ne [System.Management.Automation.SignatureStatus]::Valid -or $null -eq $signature.SignerCertificate) {
            Throw-SafeFailure -Stage 'signature' -Code 'not_valid'
        }
        $signerName = $signature.SignerCertificate.GetNameInfo([Security.Cryptography.X509Certificates.X509NameType]::SimpleName, $false)
        if ($signerName -cne 'Microsoft Corporation' -or
            $signature.SignerCertificate.Subject -notmatch '(?:^|,\s*)(?:CN|O)=Microsoft Corporation(?:,|$)') {
            Throw-SafeFailure -Stage 'signature' -Code 'wrong_signer'
        }

        $probeSource = Join-Path $RepoRoot 'tests/probe'
        $build = [Diagnostics.ProcessStartInfo]::new()
        $build.FileName = 'go'
        $build.WorkingDirectory = $probeSource
        $build.UseShellExecute = $false
        $build.CreateNoWindow = $true
        $build.RedirectStandardOutput = $true
        $build.RedirectStandardError = $true
        $build.ArgumentList.Add('build')
        $build.ArgumentList.Add('-o')
        $build.ArgumentList.Add($probePath)
        $build.ArgumentList.Add('./cmd/assetcheck')
        $builder = [Diagnostics.Process]::new()
        $builder.StartInfo = $build
        $buildStdout = $null
        $buildStderr = $null
        $builderStarted = $false
        try {
            if (-not $builder.Start()) { Throw-SafeFailure -Stage 'build' -Code 'start_failed' }
            $builderStarted = $true
            $buildStdout = $builder.StandardOutput.ReadToEndAsync()
            $buildStderr = $builder.StandardError.ReadToEndAsync()
            if (-not $builder.WaitForExit(120000)) {
                $builder.Kill($true)
                if (-not $builder.WaitForExit(5000)) {
                    Throw-SafeFailure -Stage 'cleanup' -Code 'process_not_exited'
                }
                $null = $buildStdout.GetAwaiter().GetResult()
                $null = $buildStderr.GetAwaiter().GetResult()
                Throw-SafeFailure -Stage 'build' -Code 'timeout'
            }
            $null = $buildStdout.GetAwaiter().GetResult()
            $null = $buildStderr.GetAwaiter().GetResult()
            if ($builder.ExitCode -ne 0) { Throw-SafeFailure -Stage 'build' -Code 'failed' }
        }
        finally {
            if ($builderStarted -and -not $builder.HasExited) {
                try {
                    $builder.Kill($true)
                    $null = $builder.WaitForExit(5000)
                }
                catch { }
            }
            if ($builderStarted -and $builder.HasExited) {
                if ($null -ne $buildStdout) { $null = $buildStdout.GetAwaiter().GetResult() }
                if ($null -ne $buildStderr) { $null = $buildStderr.GetAwaiter().GetResult() }
            }
            $builder.Dispose()
        }

        $portReservation = Get-RandomHighUdpReservation
        do { $v6Reservation = Get-RandomHighUdpReservation } while ($v6Reservation.Port -eq $portReservation.Port)
        $properties = @(
            'server-name=MagicStar asset verification',
            'gamemode=survival',
            'online-mode=true',
            'allow-list=true',
            'enable-lan-visibility=false',
            "server-port=$($portReservation.Port)",
            "server-portv6=$($v6Reservation.Port)",
            'level-name=disposable'
        ) -join "`r`n"
        [IO.File]::WriteAllText((Join-Path $runDir 'server.properties'), $properties + "`r`n", [Text.UTF8Encoding]::new($false))

        $psi = [Diagnostics.ProcessStartInfo]::new()
        $psi.FileName = $exePath
        $psi.WorkingDirectory = $runDir
        $psi.UseShellExecute = $false
        $psi.RedirectStandardOutput = $true
        $psi.RedirectStandardError = $true
        $psi.RedirectStandardInput = $true
        $psi.CreateNoWindow = $true
        $process = [Diagnostics.Process]::new()
        $process.StartInfo = $psi
        $outputSubscription = Register-ObjectEvent -InputObject $process -EventName OutputDataReceived `
            -SourceIdentifier $outputSourceIdentifier
        $errorSubscription = Register-ObjectEvent -InputObject $process -EventName ErrorDataReceived `
            -SourceIdentifier $errorSourceIdentifier
        $port = $portReservation.Port
        $portReservation.Client.Dispose()
        $portReservation = $null
        $v6Reservation.Client.Dispose()
        $v6Reservation = $null
        if (-not $process.Start()) { Throw-SafeFailure -Stage 'startup' -Code 'start_failed' }
        $serverStarted = $true
        $process.BeginOutputReadLine()
        $process.BeginErrorReadLine()

        $deadline = [DateTime]::UtcNow.AddSeconds(60)
        while ([DateTime]::UtcNow -lt $deadline -and $startupState.StartedCount -eq 0) {
            if ($process.HasExited) { Throw-SafeFailure -Stage 'startup' -Code 'exited' }
            Receive-BdsProcessEvents -OutputSourceIdentifier $outputSourceIdentifier `
                -ErrorSourceIdentifier $errorSourceIdentifier -State $startupState `
                -ExpectedVersion $Version -ParseStartupEvidence
            Start-Sleep -Milliseconds 50
        }
        Start-Sleep -Milliseconds 200
        Receive-BdsProcessEvents -OutputSourceIdentifier $outputSourceIdentifier `
            -ErrorSourceIdentifier $errorSourceIdentifier -State $startupState `
            -ExpectedVersion $Version -ParseStartupEvidence
        if ($startupState.VersionCount -ne 1 -or $startupState.BuildCount -ne 1 -or
            $startupState.StartedCount -ne 1 -or $null -eq $startupState.BuildId) {
            Throw-SafeFailure -Stage 'startup' -Code 'required_lines'
        }
        [long]$numericBuildId = 0
        if (-not [long]::TryParse(
            $startupState.BuildId,
            [Globalization.NumberStyles]::None,
            [Globalization.CultureInfo]::InvariantCulture,
            [ref]$numericBuildId
        )) {
            Throw-SafeFailure -Stage 'startup' -Code 'invalid_build_id'
        }

        $positive = Invoke-AssetProbe -ProbePath $probePath -Port $port -Protocol $Protocol `
            -ExpectedOutcome 'network_settings' -Control 'positive'
        Receive-BdsProcessEvents -OutputSourceIdentifier $outputSourceIdentifier `
            -ErrorSourceIdentifier $errorSourceIdentifier -State $startupState `
            -ExpectedVersion $Version -ParseStartupEvidence
        $lower = Invoke-AssetProbe -ProbePath $probePath -Port $port -Protocol ($Protocol - 1) `
            -ExpectedOutcome 'version_mismatch' -Control 'lower'
        Receive-BdsProcessEvents -OutputSourceIdentifier $outputSourceIdentifier `
            -ErrorSourceIdentifier $errorSourceIdentifier -State $startupState `
            -ExpectedVersion $Version -ParseStartupEvidence
        $upper = Invoke-AssetProbe -ProbePath $probePath -Port $port -Protocol ($Protocol + 1) `
            -ExpectedOutcome 'version_mismatch' -Control 'upper'
        Receive-BdsProcessEvents -OutputSourceIdentifier $outputSourceIdentifier `
            -ErrorSourceIdentifier $errorSourceIdentifier -State $startupState `
            -ExpectedVersion $Version -ParseStartupEvidence
        try { $process.StandardInput.WriteLine('stop'); $process.StandardInput.Flush() } catch { }

        $result = [ordered]@{
            schema_version = 1
            asset_verified = $true
            codec_runtime_development_authorized = $false
            version = $Version
            protocol = $Protocol
            official_url = $download.OfficialUrl
            archive_filename = $archiveName
            archive_size = $archiveDigest.Length
            archive_sha256 = $archiveDigest.Sha256
            zip_entry_count = $zipInfo.EntryCount
            zip_expanded_bytes = $zipInfo.ExpandedBytes
            exe_size = $exeDigest.Length
            exe_sha256 = $exeDigest.Sha256
            authenticode_status = 'Valid'
            signer_subject = $signature.SignerCertificate.Subject
            signer_thumbprint = $signature.SignerCertificate.Thumbprint
            build_id = $numericBuildId
            positive_outcome = $positive
            lower_control_outcome = $lower
            upper_control_outcome = $upper
            outbound_application_packets = 1
            login_packets_sent = 0
        }
    }
    catch { $operationError = $_.Exception }
    finally {
        if ($null -ne $portReservation) { $portReservation.Client.Dispose() }
        if ($null -ne $v6Reservation) { $v6Reservation.Client.Dispose() }
        if ($null -ne $process) {
            try {
                if ($serverStarted -and -not $process.HasExited) {
                    try { $process.StandardInput.WriteLine('stop'); $process.StandardInput.Flush() } catch { }
                    if (-not $process.WaitForExit(10000)) {
                        $process.Kill($true)
                        if (-not $process.WaitForExit(5000)) { $cleanupFailed = $true }
                    }
                }
            }
            catch { $cleanupFailed = $true }
            if ($serverStarted -and $process.HasExited) {
                $drainDeadline = [DateTime]::UtcNow.AddSeconds(2)
                do {
                    try {
                        Receive-BdsProcessEvents -OutputSourceIdentifier $outputSourceIdentifier `
                            -ErrorSourceIdentifier $errorSourceIdentifier -State $startupState `
                            -ExpectedVersion $Version
                    }
                    catch { $cleanupFailed = $true }
                    if ($startupState.StdoutClosed -and $startupState.StderrClosed) { break }
                    Start-Sleep -Milliseconds 25
                } while ([DateTime]::UtcNow -lt $drainDeadline)
                if (-not $startupState.StdoutClosed -or -not $startupState.StderrClosed) {
                    $cleanupFailed = $true
                }
            }
            foreach ($source in @($outputSourceIdentifier, $errorSourceIdentifier)) {
                try { Unregister-Event -SourceIdentifier $source -ErrorAction SilentlyContinue } catch { }
                foreach ($queuedEvent in @(Get-Event -SourceIdentifier $source -ErrorAction SilentlyContinue)) {
                    try { Remove-Event -EventIdentifier $queuedEvent.EventIdentifier -ErrorAction SilentlyContinue } catch { }
                }
            }
            $process.Dispose()
        }
        foreach ($path in @($runDir, $staging)) {
            try { Remove-SafeTree -Root $SafeRoot -Path $path } catch { $cleanupFailed = $true }
        }
    }
    if ($cleanupFailed) { Throw-SafeFailure -Stage 'cleanup' -Code 'failed' }
    if ($null -ne $operationError) { throw $operationError }
    if ($null -eq $result) { Throw-SafeFailure -Stage 'report' -Code 'missing_result' }

    $report = [pscustomobject]$result
    Assert-ReportFields -Report $report
    $reportTemp = Assert-SafeChildPath -Root $SafeRoot -Path (Join-Path $reportsDir ("." + [guid]::NewGuid().ToString('N') + '.partial'))
    try {
        $json = $report | ConvertTo-Json -Depth 3 -Compress
        [IO.File]::WriteAllText($reportTemp, $json + "`n", [Text.UTF8Encoding]::new($false))
        Move-SafeFile -Root $SafeRoot -Source $reportTemp -Destination $reportPath
    }
    finally {
        if (Test-Path -LiteralPath $reportTemp) { Remove-SafeTree -Root $SafeRoot -Path $reportTemp }
    }
    Write-Output 'asset verifier passed'
}

try {
    $repoRoot = Get-FullNormalizedPath -Path (Join-Path $PSScriptRoot '..')
    $tmpRoot = Get-FullNormalizedPath -Path (Join-Path $repoRoot '.tmp')
    $safeRoot = Get-FullNormalizedPath -Path (Join-Path $tmpRoot 'f003-s3b-assets')
    if (Test-Path -LiteralPath $tmpRoot) {
        $tmpItem = Get-Item -LiteralPath $tmpRoot -Force
        if (($tmpItem.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
            Throw-SafeFailure -Stage 'path' -Code 'reparse_point'
        }
    }
    [IO.Directory]::CreateDirectory($safeRoot) | Out-Null
    if (((Get-Item -LiteralPath $safeRoot -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
        Throw-SafeFailure -Stage 'path' -Code 'reparse_point'
    }
    if ($PSCmdlet.ParameterSetName -eq 'SelfTest') {
        Invoke-SelfTest -SafeRoot $safeRoot
    }
    else {
        Invoke-Verification -RepoRoot $repoRoot -SafeRoot $safeRoot -Url $CandidateUrl `
            -Version $ExpectedVersion -Protocol $ExpectedProtocol -RequiredLength $ExpectedLength `
            -RequiredSha256 $ExpectedArchiveSha256
    }
}
catch {
    $stage = 'internal'
    $code = 'failed'
    if ($_.Exception.Message -match '^(?<stage>[a-z]+)\|(?<code>[a-z_]+)$') {
        $stage = $Matches['stage']
        $code = $Matches['code']
    }
    [Console]::Error.WriteLine("asset verifier failed during ${stage}: $code")
    exit 1
}
