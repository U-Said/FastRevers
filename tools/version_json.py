"""Writes fastrevers.com/version.json for a published release: the version number and the SHA-256 of each archive,
taken from GitHub's own digests of the release files. FastRevers 2.4+ reads this file (at most every 12 hours,
only if the user allowed it) and checks the downloaded archive against these hashes.

Run it only after the release is marked "latest" on GitHub (that is, after VirusTotal):
    python -I tools/version_json.py v2.6.2 D:/CLAUDE/FastRevers-site/public/version.json
"""
import json
import subprocess
import sys

REPO = 'U-Said/FastRevers'
FILES = ['FastRevers-Windows.zip', 'FastRevers-Windows-arm64.zip', 'FastRevers-macOS.zip']
OPTIONAL = ['FastRevers-Linux-x64.tar.gz', 'FastRevers-Linux-arm64.tar.gz']  # from 2.5.0


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    tag, out = sys.argv[1], sys.argv[2]
    rel = json.loads(subprocess.run(['gh', 'release', 'view', tag, '-R', REPO, '--json', 'tagName,isDraft,assets'],
                                    capture_output=True, encoding='utf-8', check=True).stdout)
    latest = json.loads(subprocess.run(['gh', 'api', f'repos/{REPO}/releases/latest'],
                                       capture_output=True, encoding='utf-8', check=True).stdout)
    if rel['isDraft'] or latest['tag_name'] != tag:
        sys.exit(f'{tag} is not the latest published release yet (latest is {latest["tag_name"]})')
    digests = {a['name']: a.get('digest', '') for a in rel['assets']}
    files = {}
    for name in FILES:
        d = digests.get(name, '')
        if not d.startswith('sha256:') or len(d) != 7 + 64:
            sys.exit(f'no sha256 digest for {name}')
        files[name] = d[7:]
    for name in OPTIONAL:
        d = digests.get(name, '')
        if d.startswith('sha256:') and len(d) == 7 + 64:
            files[name] = d[7:]
    data = {'version': tag.lstrip('v'), 'files': files}
    with open(out, 'wb') as f:
        f.write((json.dumps(data, indent=1) + '\n').encode())
    print(json.dumps(data, indent=1))


if __name__ == '__main__':
    main()
