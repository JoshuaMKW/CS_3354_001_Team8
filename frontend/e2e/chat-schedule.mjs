import assert from 'node:assert/strict';
import { chromium } from 'playwright';

const base = 'http://127.0.0.1:3000';
const account = { name: 'Schedule chat test', email: 'chat-' + Date.now() + '@cramberry.test', password: 'Test123456!' };
const registered = await fetch(base + '/api/auth/register', {method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(account)});
assert.equal(registered.status, 201);
const { token } = await registered.json();
const browser = await chromium.launch({channel:'chrome'});
const api = (path, method = 'GET', body) => fetch(base+'/api/'+path, {
  method, headers:{Authorization:'Bearer '+token,'Content-Type':'application/json'},
  body: body && JSON.stringify(body),
});
try {
  const page = await browser.newPage();
  await page.addInitScript(t => localStorage.setItem('cramberry.token', t), token);
  await page.goto(base+'/assistant');
  const input = page.locator('textarea');
  const date = new Date(Date.now()+3*86400000).toISOString().slice(0,10);
  await input.fill(`Exam 3 [${date}] - software engineering\n${date}, language paradigms (45 minutes)\n${date} Exam 3 - digital logic\ngenerate schedule`);
  await input.press('Enter');
  await page.getByText(/Add available study hours under When can you study/).first().waitFor();
  assert.equal((await (await api('tasks')).json()).length,0);
  const saveHours = async studyHours => {
    const r = await api('settings/preferences','PUT',{studyHours,personalTime:[],maxStudyMinutesPerDay:180,sessionMinutes:60,breakMinutes:10});
    assert.ok(r.ok);
  };
  await saveHours(['Mon','Tue','Wed','Thu','Fri','Sat','Sun'].map(day=>({day,start:'00:00',end:'23:59'})));
  await input.fill('generate schedule');
  await input.press('Enter');
  await page.getByText(/I used assumed study times/).first().waitFor();
  let tasks = await (await api('tasks')).json();
  assert.equal(tasks.length,3);
  assert.equal(tasks.find(t=>t.title.includes('language paradigms')).estimatedMinutes,45);
  assert.ok((await (await api('schedule')).json()).blocks.length);
  await input.fill('generate schedule');
  await input.press('Enter');
  await page.getByText(/I used assumed study times/).nth(1).waitFor();
  tasks = await (await api('tasks')).json();
  assert.equal(tasks.length,3);
  console.log('PASS pasted deadlines, no-hours guidance, explicit and assumed durations, generated blocks, and duplicate prevention');
} finally {
  await browser.close();
  await api('users/me','DELETE',{password:account.password});
}
