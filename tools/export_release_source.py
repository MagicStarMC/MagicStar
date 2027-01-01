"""Export reviewed public paths from one commit, with no repository history."""

import argparse
import gzip
from io import BytesIO
from pathlib import Path, PurePosixPath
import re
import subprocess
from zipfile import ZIP_DEFLATED, ZipFile


ROOT = Path(__file__).resolve().parents[1]
PUBLIC_FILES = {
    '.gitignore', '.gitattributes', 'LICENSE', 'README.md', 'CHANGELOG.md', 'THIRD_PARTY_NOTICES.md',
    'manifest.json', 'lip.toml', 'tooth.json', 'xmake.lua', 'assets/magicstar-icon.png',
}
README_ART = {'assets/readme/magicstar-cover.jpg', 'assets/readme/magicstar-single-port.jpg'}
REPORT_LEDGERS = {f'docs/evidence/multi-backend/{name}.csv.gz' for name in ('packets', 'standalone')}
PUBLIC_DIRECTORIES = {'config', 'docs', 'licenses', 'src', 'tests', 'tools'}
PUBLIC_SUFFIXES = {'.cpp', '.go', '.gradle', '.h', '.hpp', '.json', '.lua', '.md', '.mod',
                   '.ps1', '.py', '.sum', '.toml', '.tsv', '.txt'}
LOCAL_REFERENCES = re.compile(rb'(?i)\b[a-z]:[/\\](?![a-z*+?]\b)|'
                              rb'\.(?:codex|tmp|xmake)[/\\]|\b(?:process|feature|skill|handoff|agents)\.md\b')
CREDENTIAL_MARKERS = re.compile(rb'-----BEGIN (?:[A-Z]+ )?PRIVATE KEY-----|\bsk-[A-Za-z0-9_-]{24,}|'
                               rb'\b(?:gh[oprsu]_|github_pat_)[A-Za-z0-9_]{24,}|'
                               rb'\beyJ[A-Za-z0-9_-]{8,}\.[A-Za-z0-9_-]{10,}\.[A-Za-z0-9_-]{10,}')
REQUIRED_CONTENTS = PUBLIC_FILES | {
    '.github/ISSUE_TEMPLATE/bug-report.yml', 'assets/readme/magicstar-milestone.svg', 'tools/stage_prerelease.py',
    'assets/icons/magicstar-pixel-network.svg', 'assets/icons/magicstar-pixel-star.svg',
    'assets/icons/magicstar-pixel-terrain.svg', 'backends/121132/README.md',
    'config/backend-image.json', 'config/backend-profile.lua', 'docs/build.md',
    'config/backends/12193-image.json', 'config/backends/121132-image.json', 'config/backends/2610-image.json',
    'docs/development-1.2.md', 'tools/host_lab/development_report.py', 'tools/host_lab/check_120_registry.py',
    'tools/verify_candidate.py', 'docs/evidence/1.2.0-rc.1/matrix.json',
    'docs/evidence/1.2.0-rc.2/checkpoints.json',
    'docs/evidence/1.2.0-rc.2/gameplay.json',
    'docs/evidence/1.3.0-dev.1/offline256.json', 'docs/evidence/1.3.0-dev.1/bootstrap-819.json',
    'docs/evidence/1.3.0-dev.1/live-819.json',
    'docs/evidence/1.3.0-dev.2/dual-819.json', 'docs/evidence/1.3.0-dev.2/attack-819.json',
    'docs/evidence/1.3.0-dev.2/horse-819.json',
    '.github/workflows/offline.yml', 'tools/check_workspace.py',
    'tools/host_lab/prepare_120_replay.py', 'tools/host_lab/build_120_raknet.py', 'tools/host_lab/paired_120_report.py',
    'docs/evidence/1.2.0-dev.1/matrix.json', 'docs/evidence/1.2.0-dev.1/client-818.json',
    'docs/evidence/1.2.0-dev.1/movement.json', 'docs/evidence/1.2.0-dev.1/network.json',
    'docs/evidence/1.2.0-dev.1/adjacent.json',
    'docs/evidence/1.2.0-dev.2/matrix.json', 'docs/evidence/1.2.0-dev.2/client-818.json',
    'docs/evidence/1.2.0-dev.2/trades.json', 'docs/evidence/1.2.0-dev.2/retail.json',
    'docs/evidence/1.2.0-dev.2/network.json', 'docs/evidence/1.2.0-dev.2/adjacent.json',
    'tools/protocol_codegen/bedrock_120.py', 'tools/protocol_codegen/generate_120_items.py',
    'tools/protocol_codegen/generate_120_blocks.py', 'src/MagicStar/Registries/Blocks120.h',
    'tools/protocol_codegen/generate_120_variants.py', 'src/MagicStar/Registries/BlockItems120Data.h',
    'tools/host_lab/check_120_creative.py', 'tools/host_lab/check_120_trades.py',
    'tools/legacy_login/nethernet_network_windows.go', 'tools/legacy_login/nethernet_network_windows_test.go',
    'docs/older-hosts.md', 'docs/evidence/older-hosts.csv', 'docs/releases/1.1.0.md',
    'docs/evidence/1.1.0/replay.csv', 'docs/evidence/1.1.0/dual.json',
    'docs/evidence/1.1.0/packages.json', 'docs/evidence/1.1.0/listeners.json', 'tools/verify_release.py',
    'config/backends/targets.json', 'config/backends/2620-image.json',
    'config/backends/2632-image.json', 'config/backends/2640-image.json',
    'config/backends/2651-image.json', 'config/backends/2632-legacy-tooth.json',
    'backends/host/Host.cpp', 'backends/host/Login.cpp', 'backends/host/Connection.h', 'backends/host/xmake.lua',
    'backends/host/Companion.h', 'backends/host/Discovery.h', 'backends/host/Discovery.cpp',
    'backends/host/NetherNet.cpp', 'backends/host/NetherNet.h',
    'tools/legacy_login/nethernet2620_windows.go', 'tools/legacy_login/discovery/nethernet2620_windows.go',
    'tools/legacy_login/discovery_windows.go', 'tools/legacy_login/discovery/join.go',
    'tools/legacy_login/discovery/status.go', 'tools/legacy_login/discovery/operator.go',
    'tools/legacy_login/discovery/operator_windows.go', 'tools/legacy_login/discovery/peer_windows.go',
    'tools/legacy_login/go.mod', 'tools/legacy_login/go.sum',
    'tools/build_backend.py', 'tools/package_backend.py', 'tools/host_lab/probe.go.in',
    'tools/protocol_codegen/runtime_data.py', 'tools/host_lab/build_dual_fixture.py',
    'tools/host_lab/IsolatedDualBinding.inl',
    'licenses/COPYING', 'licenses/COPYING.LESSER', 'licenses/CloudburstMC-Data-APACHE-2.0.txt',
    'licenses/JSPrismarine-MIT.txt', 'licenses/fmt-MIT.txt', 'tests/pure/xmake.lua',
    'tools/xmake/backend_profile.lua',
    'licenses/go-raknet-MIT.txt', 'licenses/Go-BSD.txt',
    'tools/stage_mixed_lab.py', 'tools/check_managed_raknet.py',
    'tools/managed_raknet/native/msrak.def',
    'tools/managed_raknet/testdata/managed_receive.go',
    'tools/managed_raknet/testdata/queue_test.go',
    'tools/managed_raknet/testdata/retry_test.go',
    'tools/protocol_codegen/CheckLegacyUi.java',
    'tools/protocol_codegen/testdata/lab_registry_test.go.in',
    'tools/protocol_codegen/testdata/movement.go.in',
}


def git(*args):
    return subprocess.check_output(['git', '-C', str(ROOT), *args])


def public_file(name):
    path = PurePosixPath(name)
    # Signed-client runs produce private JSON sidecars alongside sanitized
    # summaries. Only the explicitly reviewed files belong in a public copy.
    if path.parts[:2] == ('docs', 'evidence') and len(path.parts) >= 3 and path.parts[2].startswith(('1.2.0-', '1.3.0-')):
        return name in REQUIRED_CONTENTS
    return name in REQUIRED_CONTENTS or name in README_ART or name in REPORT_LEDGERS or (
        len(path.parts) > 1
        and path.parts[0] in PUBLIC_DIRECTORIES
        and not any(part.startswith('.') or part in {'build', 'bin', '__pycache__'} for part in path.parts)
        and path.suffix in PUBLIC_SUFFIXES
    )


def path_groups(files, budget=20000):
    """Keep the Windows command line below 32K characters, including quoting."""
    group = []
    length = 0
    for path in files:
        # A Windows command line is UTF-16. Count escaping and separators too.
        cost = len(path.encode('utf-16-le')) // 2 + path.count('"') + 3
        if cost > budget:
            raise ValueError(f'Path is too long to export: {path}')
        if length + cost > budget:
            yield group
            group, length = [], 0
        group.append(path)
        length += cost
    if group:
        yield group


def archive(commit):
    revision = git('rev-parse', '--verify', '--end-of-options', f'{commit}^{{commit}}').decode().strip()
    files = []
    for record in git('ls-tree', '-rz', revision).split(b'\0'):
        if not record:
            continue
        metadata, name = record.split(b'\t', 1)
        path = name.decode('utf-8')
        if public_file(path):
            if not metadata.startswith((b'100644 blob ', b'100755 blob ')):
                raise ValueError(f'Public path must be a regular file: {path}')
            files.append(path)
    merged = BytesIO()
    with ZipFile(merged, 'w', compression=ZIP_DEFLATED) as result:
        result.comment = revision.encode('ascii')
        for group in path_groups(files):
            raw = git('--literal-pathspecs', 'archive', '--format=zip', revision, '--', *group)
            with ZipFile(BytesIO(raw)) as part:
                members = [entry for entry in part.infolist() if not entry.is_dir()]
                if sorted(entry.filename for entry in members) != sorted(group):
                    raise ValueError('Archive chunk differs from the reviewed path list')
                for entry in members:
                    result.writestr(entry, part.read(entry), compress_type=ZIP_DEFLATED)
    payload = merged.getvalue()
    with ZipFile(BytesIO(payload)) as bundle:
        entries = {entry.filename for entry in bundle.infolist() if not entry.is_dir()}
        if entries != set(files):
            raise ValueError('Archive contents differ from the reviewed path list')
        if missing := REQUIRED_CONTENTS - entries:
            raise ValueError(f'Missing public files: {", ".join(sorted(missing))}')
        for name in sorted(entries - README_ART - {'assets/magicstar-icon.png', '.gitignore', '.gitattributes'}):
            content = bundle.read(name)
            if name in REPORT_LEDGERS:
                with gzip.GzipFile(fileobj=BytesIO(content)) as stream:
                    content = stream.read((64 << 20) + 1)
                if len(content) > 64 << 20 or not content.startswith(b'host,client,'):
                    raise ValueError(f'Unexpected report ledger: {name}')
            if LOCAL_REFERENCES.search(content) or CREDENTIAL_MARKERS.search(content):
                raise ValueError(f'Review private references in {name}')
    return payload, len(files)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--commit', default='HEAD')
    args = parser.parse_args()
    try:
        payload, count = archive(args.commit)
        with args.output.open('xb') as dest:
            dest.write(payload)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f'{error}\n')
    print(f'Exported {count} public files to {args.output}')


if __name__ == '__main__':
    main()
