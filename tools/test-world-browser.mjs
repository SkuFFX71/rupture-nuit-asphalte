import fs from 'node:fs';
import {execFileSync} from 'node:child_process';
import {chromium} from 'playwright';
import assert from 'node:assert/strict';
const browser=await chromium.launch({headless:true});
try{
 const page=await browser.newPage({acceptDownloads:true});const errors=[];page.on('pageerror',e=>errors.push(e.message));
 await page.goto('http://127.0.0.1:8768/bfc/world-engine/studio.html');
 await page.waitForFunction(()=>!document.getElementById('load').disabled,{},{timeout:60000});
 await page.selectOption('#radius','150');await page.click('#load');
 await page.waitForFunction(()=>!document.getElementById('glb').disabled,{},{timeout:120000});
 assert.match(await page.locator('#status').innerText(),/bâtiments/);
 await page.click('#suggest');
 const projectEvent=page.waitForEvent('download');await page.click('#project');const project=await projectEvent;const projectPath=await project.path();assert.ok(projectPath);
 await page.locator('#importProject').setInputFiles(projectPath);await page.waitForFunction(()=>document.getElementById('status').textContent.includes('restaurés'),{},{timeout:120000});
 const download=page.waitForEvent('download');await page.click('#glb');const file=await download;assert.match(file.suggestedFilename(),/\.glb$/);const glb=fs.readFileSync(await file.path());assert.equal(glb.readUInt32LE(0),0x46546c67);assert.equal(glb.readUInt32LE(8),glb.length);const model=JSON.parse(glb.subarray(20,20+glb.readUInt32LE(12)).toString());assert.ok(model.accessors[0].count>0);
 await page.goto('http://127.0.0.1:8768/bfc/world-engine/');await page.waitForFunction(()=>!document.getElementById('generate').disabled,{},{timeout:60000});
 await page.selectOption('#radius','500');await page.click('#addTown');await page.fill('#town','Saint-Germain-du-Bois');await page.click('#addTown');assert.equal(await page.locator('#queue button').count(),2);await page.click('#inspect');assert.match(await page.locator('#coverageSummary').innerText(),/tuiles/);
 await page.click('#generate');await page.waitForFunction(()=>!document.getElementById('report').disabled,{},{timeout:120000});assert.match(await page.locator('#status').innerText(),/Terminé/);
 const reportEvent=page.waitForEvent('download');await page.click('#report');const report=JSON.parse(fs.readFileSync(await (await reportEvent).path(),'utf8'));assert.equal(report.centers.length,2);assert.ok(report.totals.seen>0);assert.equal(new Set(report.tiles).size,report.tiles.length);
 if(await page.locator('#download').isEnabled()){const event=page.waitForEvent('download');await page.click('#download');const patch=await event;const out=execFileSync('python',['tools/apply-world-patch.py',await patch.path()],{encoding:'utf8'});assert.match(out,/Dry run/);console.log(out)}else{assert.equal(report.totals.added+report.totals.facades,0)}
 assert.deepEqual(errors,[]);await page.screenshot({path:'world-studio-test.png',fullPage:true});
 console.log('Real regional data loaded and GLB download completed.');
}finally{await browser.close()}
