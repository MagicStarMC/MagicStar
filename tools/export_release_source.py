"""Export reviewed public paths from one commit, with no repository history."""

import argparse
from io import BytesIO
from pathlib import Path, PurePosixPath
import re
import subprocess
from zipfile import ZipFile


ROOT = Path(__file__).resolve().parents[1]
PUBLIC_FILES = {
    '.gitignore', '.gitattributes', 'LICENSE', 'README.md', 'CHANGELOG.md', 'THIRD_PARTY_NOTICES.md',
    'manifest.json', 'lip.toml', 'tooth.json', 'xmake.lua', 'assets/magicstar-icon.png',
}
README_ART = {'assets/readme/magicstar-cover.jpg', 'assets/readme/magicstar-single-port.jpg'}
PUBLIC_DIRECTORIES = {'config', 'docs', 'licenses', 'src', 'tests', 'tools'}
PUBLIC_SUFFIXES = {'.cpp', '.go', '.gradle', '.h', '.hpp', '.json', '.lua', '.md', '.mod',
                   '.ps1', '.py', '.sum', '.toml', '.tsv', '.txt'}
LOCAL_REFERENCES = re.compile(rb'(?i)\b[a-z]:[/\\](?![a-z*+?]\b)|'
                              rb'\.(?:codex|tmp|xmake)[/\\]|\b(?:process|feature|skill|handoff|agents)\.md\b')
CREDENTIAL_MARKERS = re.compile(rb'-----BEGIN (?:[A-Z]+ )?PRIVATE KEY-----|\bsk-[A-Za-z0-9_-]{24,}|'
                               rb'\b(?:gh[oprsu]_|github_pat_)[A-Za-z0-9_]{24,}|'
                               rb'\beyJ[A-Za-z0-9_-]{8,}\.[A-Za-z0-9_-]{10,}\.[A-Za-z0-9_-]{10,}')
REQUIRED_CONTENTS = PUBLIC_FILES | {
    'config/backend-image.json', 'config/backend-profile.lua', 'docs/build.md',
    'licenses/COPYING', 'licenses/COPYING.LESSER', 'licenses/CloudburstMC-Data-APACHE-2.0.txt',
    'licenses/JSPrismarine-MIT.txt', 'licenses/fmt-MIT.txt', 'tests/pure/xmake.lua',
    'tools/xmake/backend_profile.lua',
}


def git(*args):
    return subprocess.check_output(['git', '-C', str(ROOT), *args])


def public_file(name):
    path = PurePosixPath(name)
    return name in REQUIRED_CONTENTS or name in README_ART or (
        len(path.parts) > 1
        and path.parts[0] in PUBLIC_DIRECTORIES
        and not any(part.startswith('.') or part in {'build', 'bin', '__pycache__'} for part in path.parts)
        and path.suffix in PUBLIC_SUFFIXES
    )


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
    payload = git('archive', '--format=zip', revision, '--', *files)
    with ZipFile(BytesIO(payload)) as bundle:
        entries = {entry.filename for entry in bundle.infolist() if not entry.is_dir()}
        if entries != set(files):
            raise ValueError('Archive contents differ from the reviewed path list')
        if missing := REQUIRED_CONTENTS - entries:
            raise ValueError(f'Missing public files: {", ".join(sorted(missing))}')
        for name in sorted(entries - README_ART - {'assets/magicstar-icon.png', '.gitignore', '.gitattributes'}):
            content = bundle.read(name)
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
