"""Check the private .env PostgreSQL connection without exposing credentials."""
import ctypes
import json
import os
from pathlib import Path
import socket
import sys
from urllib.parse import urlsplit, unquote

root = Path(__file__).resolve().parents[1]
values = {}
for line in (root / 'backend/.env').read_text(encoding='utf-8-sig').splitlines():
    if '=' in line and not line.lstrip().startswith('#'):
        key, value = line.split('=', 1)
        values[key.strip()] = value.strip().strip('\"\'')
url = values.get('CRAMBERRY_DATABASE_URL') or values.get('SUPABASE_DATABASE_URL')
if not url:
    raise SystemExit('No database connection string is configured in backend/.env.')
parsed = urlsplit(url)
print('Testing the database address from backend/.env; credentials hidden.', flush=True)
try:
    addresses = socket.getaddrinfo(parsed.hostname, parsed.port or 5432, type=socket.SOCK_STREAM)
    print('DNS address families: ' + ', '.join(sorted({'IPv6' if a[0] == socket.AF_INET6 else 'IPv4' for a in addresses})), flush=True)
except socket.gaierror as error:
    print('DNS lookup failed: ' + str(error), flush=True)
    if not os.environ.get('SUPABASE_PROBE_HOSTADDR'):
        raise SystemExit(2)
directory = root / 'backend/out/build/Release'
dll_directory = os.add_dll_directory(str(directory))
pq = ctypes.CDLL(str(directory / 'LIBPQ.dll'))
pq.PQconnectdb.argtypes = [ctypes.c_char_p]; pq.PQconnectdb.restype = ctypes.c_void_p
pq.PQstatus.argtypes = [ctypes.c_void_p]; pq.PQstatus.restype = ctypes.c_int
pq.PQerrorMessage.argtypes = [ctypes.c_void_p]; pq.PQerrorMessage.restype = ctypes.c_char_p
pq.PQexec.argtypes = [ctypes.c_void_p, ctypes.c_char_p]; pq.PQexec.restype = ctypes.c_void_p
pq.PQresultStatus.argtypes = [ctypes.c_void_p]; pq.PQresultStatus.restype = ctypes.c_int
pq.PQclear.argtypes = [ctypes.c_void_p]
pq.PQfinish.argtypes = [ctypes.c_void_p]
def clean(message):
    for secret in [url, parsed.password, unquote(parsed.password or '')]:
        if secret: message = message.replace(secret, '[REDACTED]')
    return message
options = 'connect_timeout=8&sslmode=require'
if os.environ.get('SUPABASE_PROBE_HOSTADDR'):
    import ipaddress
    address = str(ipaddress.ip_address(os.environ['SUPABASE_PROBE_HOSTADDR']))
    options += '&hostaddr=' + address
connection = pq.PQconnectdb((url + ('&' if '?' in url else '?') + options).encode())
try:
    if pq.PQstatus(connection) != 0:
        print('Connection failed: ' + clean(pq.PQerrorMessage(connection).decode(errors='replace')))
        raise SystemExit(3)
    for statement in [b'BEGIN', b'CREATE TEMP TABLE cramberry_connection_probe(value text)', b"INSERT INTO cramberry_connection_probe VALUES ('connection verified')", b'SELECT value FROM cramberry_connection_probe', b'ROLLBACK']:
        result = pq.PQexec(connection, statement)
        try:
            if pq.PQresultStatus(result) not in (1, 2):
                raise RuntimeError(clean(pq.PQerrorMessage(connection).decode(errors='replace')))
        finally: pq.PQclear(result)
    print('PASS: encrypted PostgreSQL connection, temporary-table write and read, transaction rollback. No permanent data changed.')
finally:
    pq.PQfinish(connection)
