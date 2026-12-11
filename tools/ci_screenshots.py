"""Extract the editor screenshots that CI prints into the Windows test log as base64 PNG.
Usage: gh api repos/<owner>/<repo>/actions/jobs/<job>/logs | python3 -I tools/ci_screenshots.py <out-dir>"""
import base64, os, re, sys
out = sys.argv[1]; os.makedirs(out, exist_ok=True)
name, chunks = None, []
for line in sys.stdin:
    line = re.sub(r'^\S+Z ', '', line.rstrip('\n'))   # drop the log timestamp
    m = re.match(r'=====PNG-BEGIN (\S+)=====', line)
    if m: name, chunks = m.group(1), []; continue
    if line.startswith('=====PNG-END') and name:
        with open(os.path.join(out, name + '.png'), 'wb') as f: f.write(base64.b64decode(''.join(chunks)))
        print('wrote', name + '.png'); name = None; continue
    if name: chunks.append(line.strip())
