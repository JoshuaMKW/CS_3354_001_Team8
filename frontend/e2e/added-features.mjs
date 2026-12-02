import assert from 'node:assert/strict';
import { chromium } from 'playwright';
const base = 'http://127.0.0.1:3000';
const password = 'BrowserTest123!';
const auth = await fetch(base+'/api/auth/register', {method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({name:'PDF and timer test',email:`ui-${Date.now()}@cramberry.test`,password})}).then(r=>r.json());
assert.ok(auth.token);
const browser = await chromium.launch({channel:process.env.PLAYWRIGHT_CHANNEL || 'chrome'});
try {
 const context = await browser.newContext();
 await context.addInitScript(token=>localStorage.setItem('cramberry.token',token),auth.token);
 const page = await context.newPage();
 await page.goto(base);
 await page.getByRole('button',{name:'Start',exact:true}).click();
 await page.reload();
 await page.getByText('Session in progress',{exact:true}).waitFor();
 await page.getByRole('button',{name:'Pause',exact:true}).click();
 await page.reload();
 await page.getByText('Paused',{exact:true}).waitFor();
 console.log('PASS timer survives reload while running and paused');
 const content = 'BT /F1 12 Tf 72 720 Td (Essay due December 15, 2027) Tj ET';
 const objects = ['<< /Type /Catalog /Pages 2 0 R >>','<< /Type /Pages /Kids [3 0 R] /Count 1 >>','<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Resources << /Font << /F1 4 0 R >> >> /Contents 5 0 R >>','<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>',`<< /Length ${content.length} >>\nstream\n${content}\nendstream`];
 let pdf='%PDF-1.4\n'; const offsets=[0];
 objects.forEach((s,i)=>{offsets.push(Buffer.byteLength(pdf));pdf+=`${i+1} 0 obj\n${s}\nendobj\n`;});
 const xref=Buffer.byteLength(pdf);pdf+=`xref\n0 6\n0000000000 65535 f \n${offsets.slice(1).map(n=>String(n).padStart(10,'0')+' 00000 n \n').join('')}trailer\n<< /Size 6 /Root 1 0 R >>\nstartxref\n${xref}\n%%EOF`;
 await page.goto(base+'/schedule/create/upload');
 await page.locator('input[type=file]').setInputFiles({name:'syllabus.pdf',mimeType:'application/pdf',buffer:Buffer.from(pdf)});
 await page.waitForFunction(()=>document.querySelector('textarea')?.value.includes('Essay due'));
 await page.getByRole('button',{name:'Find deadlines',exact:true}).click();
 await page.getByRole('button',{name:'Add 1 task',exact:true}).click();
 await page.waitForFunction(()=>document.body.innerText.includes('Added 1'));
 const tasks = await fetch(base+'/api/tasks',{headers:{Authorization:'Bearer '+auth.token}}).then(r=>r.json());
 assert.equal(tasks.length,1); assert.ok(tasks[0].title.includes('Essay'));
 console.log('PASS PDF extraction, deadline preview, and saving imported task');
} finally {
 await browser.close();
 const result = await fetch(base+'/api/users/me',{method:'DELETE',headers:{'Content-Type':'application/json',Authorization:'Bearer '+auth.token},body:JSON.stringify({password})});
 assert.equal(result.status,204);
}
