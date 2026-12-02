import assert from 'node:assert/strict';
import { chromium } from 'playwright';

const base = 'http://127.0.0.1:3000';
const account = { name: 'Chat edit test', email: 'chat-edit-' + Date.now() + '@cramberry.test', password: 'Test123456!' };
const registered = await fetch(base + '/api/auth/register', {method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(account)});
assert.equal(registered.status,201);
const { token } = await registered.json();
const api = async (path, method = 'GET', body) => {
  const response = await fetch(base+'/api/'+path,{method,headers:{Authorization:'Bearer '+token,'Content-Type':'application/json'},body:body && JSON.stringify(body)});
  assert.ok(response.ok, `${method} ${path}: ${response.status}`);
  return response.status === 204 ? null : response.json();
};
const browser = await chromium.launch({channel:'chrome'});
try {
  await api('settings/preferences','PUT',{
    studyHours:[{day:'Sun',start:'16:00',end:'21:00'}],personalTime:[],
    maxStudyMinutesPerDay:180,sessionMinutes:60,breakMinutes:10,
  });
  const dueAt = new Date(Date.now()+8*86400000).toISOString();
  await api('tasks','POST',{title:'Algebra',dueAt,estimatedMinutes:120});
  const page = await browser.newPage();
  await page.addInitScript(t=>localStorage.setItem('cramberry.token',t),token);
  await page.goto(base+'/assistant');
  const send = async (command, response) => {
    await page.locator('textarea').fill(command);
    await page.locator('textarea').press('Enter');
    await page.getByText(response).first().waitFor();
  };
  await send('Add Algebra on Sunday from 3pm to 4pm',/That block doesn.t fit your study preferences/);
  assert.equal((await api('schedule')).blocks.length,0);
  await send('Add Algebra on Sunday from 4pm to 5pm',/Added Algebra on Sun/);
  await send('Add Algebra on Sunday from 7pm to 8pm',/Added Algebra on Sun 7/);
  await send('Delete Algebra',/More than one block matches/);
  assert.equal((await api('schedule')).blocks.length,2);
  await send('Move Algebra on Sunday at 4pm to Sunday from 5pm to 6pm',/Moved Algebra to Sun/);
  await send('Rename Algebra on Sunday at 5pm to Algebra practice',/Renamed Algebra to Algebra practice/);
  await send('Delete Algebra practice on Sunday at 5pm',/Removed Algebra practice/);
  const {blocks} = await api('schedule');
  assert.equal(blocks.length,1);
  assert.equal(blocks[0].start,'19:00');
  assert.equal((await api('tasks')).length,1);
  console.log('PASS chat add, move, rename, delete, ambiguous request, and availability validation');
} finally {
  await browser.close();
  await api('users/me','DELETE',{password:account.password});
}
