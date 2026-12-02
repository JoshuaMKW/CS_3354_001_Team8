import json, urllib.request, urllib.error, uuid
from datetime import datetime,timedelta,timezone
base='http://127.0.0.1:3000'
token=None
password='LocalAiTest123!'
def call(path,body=None,method='POST'):
 h={'Content-Type':'application/json'}
 if token:h['Authorization']='Bearer '+token
 req=urllib.request.Request(base+path,data=json.dumps(body).encode() if body is not None else None,headers=h,method=method)
 try:r=urllib.request.urlopen(req,timeout=100)
 except urllib.error.HTTPError as e:r=e
 data=r.read()
 assert r.status<300,(path,r.status,data[:200])
 return json.loads(data) if data else None
try:
 token=call('/api/auth/register',{'name':'Live AI test','email':uuid.uuid4().hex+'@cramberry.test','password':password})['token']
 call('/api/settings/preferences',{'studyHours':[{'day':d,'start':'08:00','end':'22:00'} for d in ['Mon','Tue','Wed','Thu','Fri','Sat','Sun']],'personalTime':[],'maxStudyMinutesPerDay':180,'sessionMinutes':30,'breakMinutes':10},'PUT')
 call('/api/tasks',{'title':'Review algebra notes','estimatedMinutes':30,'dueAt':(datetime.now(timezone.utc)+timedelta(days=3)).strftime('%Y-%m-%dT%H:%M:00Z')})
 result=call('/api/agent/chat',{'message':'Give one short study tip for my task.'})
 assert len(result['reply'])>0
 print('PASS live OpenRouter chat')
 result=call('/api/agent/estimate',{'title':'Review ten pages of algebra notes'})
 assert 1<=result['minutes']<=10080
 print('PASS live OpenRouter effort estimate')
 result=call('/api/agent/generate',{})
 assert len(result['schedule'])>0
 print('PASS schedule generation; engine='+result['engine'])
finally:
 if token:call('/api/users/me',{'password':password},'DELETE')
