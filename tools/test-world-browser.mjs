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
 await page.click('#suggest');const download=page.waitForEvent('download');await page.click('#glb');const file=await download;assert.match(file.suggestedFilename(),/\.glb$/);
 assert.deepEqual(errors,[]);await page.screenshot({path:'world-studio-test.png',fullPage:true});
 console.log('Real regional data loaded and GLB download completed.');
}finally{await browser.close()}
