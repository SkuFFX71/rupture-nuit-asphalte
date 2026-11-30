import fs from 'node:fs';
import {chromium,devices} from 'playwright';
const browser=await chromium.launch({headless:true,args:['--use-angle=swiftshader','--enable-unsafe-swiftshader']});
const page=await browser.newPage({...devices['iPhone 12'],defaultBrowserType:'chromium',deviceScaleFactor:1});
const errors=[];page.on('pageerror',e=>{errors.push(e.message);console.error(e.message)});page.on('console',m=>{if(/WebGLProgram|GL_INVALID|INVALID_VALUE/.test(m.text()))errors.push(m.text())});
try{
 await page.addInitScript(()=>localStorage.setItem('rupture-bfc-career-v1',JSON.stringify({version:1,cash:1000,selected:'bmw-116i',cars:['bmw-116i'],results:{ouverture:{place:1,time:66,purse:1100}},parts:{},paints:{},properties:{}})));
 await page.goto('http://127.0.0.1:8768/bfc/?worldengine=1&safe=1&v=2.0.1&quality=low&createur=1',{timeout:90000,waitUntil:'domcontentloaded'});
 await page.locator('#play').tap({timeout:90000});
 await page.waitForFunction(()=>typeof status!=='undefined'&&status==='racing'&&typeof bfcRegion!=='undefined'&&bfcRegion?.safeStartup&&bfcRegion.tiles.size>0,{},{timeout:180000});
 const result=await page.evaluate(()=>({status,tiles:bfcRegion.tiles.size,targets:bfcRegion.targets?.size,quality:bfcRegion.quality?.level,safe:bfcRegion.safeStartup,atlas:bfcRegion.buildingMaterial?.userData.worldPbr?.ready?.value,gl:renderer.getContext().getError()}));
 console.log('Mobile startup',JSON.stringify(result));if(!result.safe||result.quality!=='low'||result.atlas!==0||result.gl!==0||errors.length)throw Error(JSON.stringify({result,errors}));
}finally{await page.screenshot({path:'mobile-startup.png',timeout:30000}).catch(()=>{});await browser.close()}
