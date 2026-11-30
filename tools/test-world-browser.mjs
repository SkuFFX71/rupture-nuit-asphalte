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
 const download=page.waitForEvent('download');await page.click('#glb');const file=await download;assert.match(file.suggestedFilename(),/\.glb$/);
 await page.goto('http://127.0.0.1:8768/bfc/world-engine/');await page.waitForFunction(()=>!document.getElementById('generate').disabled,{},{timeout:60000});
 await page.selectOption('#radius','500');await page.click('#inspect');assert.match(await page.locator('#coverageSummary').innerText(),/tuiles/);
 await page.click('#generate');await page.waitForFunction(()=>!document.getElementById('report').disabled,{},{timeout:120000});assert.match(await page.locator('#status').innerText(),/Terminé/);
 assert.deepEqual(errors,[]);await page.screenshot({path:'world-studio-test.png',fullPage:true});
 console.log('Real regional data loaded and GLB download completed.');
}finally{await browser.close()}
