"""Package sources and this computer's built Windows runtime, excluding private data."""
from pathlib import Path
import re
import subprocess
import zipfile

root = Path(__file__).resolve().parents[1]
names = subprocess.check_output(['git', 'ls-files', '--cached', '--others', '--exclude-standard', '-z'], cwd=root).decode().split('\0')
files = {root / name for name in names if name and (root / name).is_file()}
files.update((root / 'frontend/dist').rglob('*'))
files.update((root / 'backend/out/build/Release').glob('*.dll'))
files.add(root / 'backend/out/build/Release/cramberry_server.exe')
files = {p for p in files if p.is_file() and p.name != '.env' and not p.name.endswith(('.db', '.db-wal', '.db-shm'))}
private = (root / 'backend/.env').read_text(encoding='utf-8-sig')
secrets = []
for line in private.splitlines():
    match = re.match(r'(BREVO_API_KEY|OPENROUTER_API_KEY|GEMINI_API_KEY|CRAMBERRY_DATABASE_URL|SUPABASE_DATABASE_URL)=(.+)', line)
    if match and len(match[2].strip()) > 12:
        secrets.append(match[2].strip().encode())
for path in files:
    data = path.read_bytes()
    if any(secret in data for secret in secrets) or re.search(rb'(?:sk-or-v1-[a-f0-9]{40,}|xkeysib-[a-f0-9]{40,})', data):
        raise SystemExit('Private credential detected in: ' + str(path.relative_to(root)))
target = root.parent / 'Cramberry-local.zip'
with zipfile.ZipFile(target, 'w', zipfile.ZIP_DEFLATED) as archive:
    for path in sorted(files):
        archive.write(path, 'Cramberry/' + path.relative_to(root).as_posix())
print(f'Packaged {len(files)} files; credentials and databases excluded. Size: {target.stat().st_size / 1048576:.1f} MB')
