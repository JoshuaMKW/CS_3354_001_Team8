"""Run only against scripts/start.mjs --test (isolated SQLite, AI disabled)."""
import base64
import hashlib
import hmac
import json
import struct
import time
import urllib.error
import urllib.request
import uuid
from datetime import datetime, timedelta, timezone

BASE = 'http://127.0.0.1:3000'

def call(method, path, body=None, token=None, expected=200):
    headers = {'Content-Type': 'application/json'}
    if token:
        headers['Authorization'] = 'Bearer ' + token
    req = urllib.request.Request(BASE + path, data=json.dumps(body).encode() if body is not None else None, headers=headers, method=method)
    try:
        response = urllib.request.urlopen(req, timeout=90)
    except urllib.error.HTTPError as error:
        response = error
    data = response.read()
    assert response.status == expected, (method, path, response.status, data[:300])
    return json.loads(data) if data else None

def code(secret, step):
    digest = hmac.new(base64.b32decode(secret), struct.pack('>Q', step), hashlib.sha1).digest()
    offset = digest[-1] & 15
    return str((struct.unpack('>I', digest[offset:offset+4])[0] & 0x7fffffff) % 1000000).zfill(6)

suffix = uuid.uuid4().hex[:10]
password = 'LocalTest123!'
emails = [f'{suffix}-{i}@cramberry.test' for i in range(2)]
tokens = [call('POST', '/api/auth/register', {'name': 'Feature test', 'email': email, 'password': password}, expected=201)['token'] for email in emails]
a, b = tokens
due = (datetime.now(timezone.utc) + timedelta(days=3)).strftime('%Y-%m-%dT%H:%M:00Z')
parent = call('POST', '/api/tasks', {'title': 'Parent effort', 'dueAt': due, 'estimatedMinutes': 60}, a, 201)
child = call('POST', f'/api/tasks/{parent["id"]}/subtasks', {'title': 'Child effort', 'dueAt': due, 'estimatedMinutes': 30}, a, 201)
assert call('GET', '/api/task-links', token=a)[child['id']] == parent['id']
assert call('GET', '/api/task-links', token=b) == {}
call('POST', f'/api/tasks/{parent["id"]}/subtasks', {'title': 'Intrusion', 'dueAt': due, 'estimatedMinutes': 30}, b, 404)
call('GET', '/api/tasks', expected=401)
print('PASS subtasks, authentication, and account isolation')
share = call('POST', '/api/schedule/shares', {'email': emails[1]}, a, 201)
call('GET', '/api/schedule/shared-with-me/' + share['id'], token=b)
call('DELETE', '/api/schedule/shares/' + share['id'], token=b, expected=404)
call('DELETE', '/api/schedule/shares/' + share['id'], token=a, expected=204)
call('GET', '/api/schedule/shared-with-me/' + share['id'], token=b, expected=404)
print('PASS share, recipient-only access, owner-only revoke, revoked access')
call('POST', '/api/agent/estimate', {'title': ''}, a, 400)
call('POST', '/api/agent/estimate', {'title': 'Essay'}, a, 503)
secret = call('POST', '/api/mfa/setup', {}, a)['secret']
step = int(time.time()) // 30
call('POST', '/api/mfa/enable', {'code': 'invalid'}, a, 400)
call('POST', '/api/mfa/enable', {'code': code(secret, step - 1)}, a, 204)
call('GET', '/api/users/me', token=a, expected=401)
call('POST', '/api/auth/login', {'email': emails[0], 'password': password}, expected=401)
a = call('POST', '/api/auth/login', {'email': emails[0], 'password': password, 'code': code(secret, step)})['token']
call('POST', '/api/auth/login', {'email': emails[0], 'password': password, 'code': code(secret, step)}, expected=401)
assert call('GET', '/api/mfa', token=a)['enabled']
call('DELETE', '/api/mfa', {'password': password, 'code': code(secret, step+1)}, a, 204)
a = call('POST', '/api/auth/login', {'email': emails[0], 'password': password})['token']
assert not call('GET', '/api/mfa', token=a)['enabled']
print('PASS MFA enrollment, invalid code, session revocation, login, replay rejection, disable')
for token in [a, b]:
    call('DELETE', '/api/users/me', {'password': password}, token, 204)
print('PASS account cleanup with subtasks and MFA records')
