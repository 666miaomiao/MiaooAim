// Run with Node and Playwright Chromium. All routes are isolated from real devices.
'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs'),path=require('node:path');
const {chromium}=require('playwright');
const root=path.resolve(__dirname,'../..');
const origin='http://127.0.0.1:48357';
const panels=JSON.parse(fs.readFileSync(path.join(root,'config/panels.json'),'utf8')).panels;
const ids=panels.filter(r=>r.id===r.canonical_id).map(r=>r.id);
const small=panels.filter(r=>r.id===r.canonical_id&&r.size_hundredths===420).map(r=>r.id);
assert.equal(ids.length,58);
assert.deepEqual(small,[0,26,27,35,36,37,38,40,41]);
async function exercise(browser,width){
 const page=await browser.newPage({viewport:{width,height:900},hasTouch:width<500,isMobile:width<500,serviceWorkers:'block'});
 page.setDefaultTimeout(16000);
 const errors=[],writes=[];
 const base={ok:true,edition:'all',panel:37,active_panel:37,pending_panel:37,busy_idle:1,pending_busy_idle:1,
   width:400,height:300,has_red:true,has_yellow:true,rotation:0,pending_rotation:0,jd37_smart_supported:true,jd37_smart:true};
 let state=base,accept=false;
 page.on('dialog',d=>d.type()==='confirm'&&accept?d.accept():d.dismiss());
 page.on('pageerror',e=>errors.push(e.message));
 await page.route('**/*',async route=>{
  const req=route.request(),u=new URL(req.url());
  if(u.origin!==origin){errors.push('external request');return route.abort()}
  if(req.method()!=='GET'){
   writes.push({path:u.pathname,data:req.postDataJSON()});
   return route.fulfill({json:{...state,ok:true,reboot_scheduled:false,reboot_required:false}});
  }
  if(u.pathname==='/panel_config')return route.fulfill({json:state});
  if(u.pathname==='/version')return route.fulfill({json:{version:'2.4.4',build:202040401}});
  const p=path.join(root,'web',u.pathname);
  if(/^\/[\w.-]+\.(css|html|js|png|json)$/.test(u.pathname)&&fs.existsSync(p))return route.fulfill({path:p});
  return route.fulfill({json:{ok:true,epd_ready:true}});
 });
 const get=selector=>page.locator(selector);
 const refresh=async patch=>{state={...base,...patch};assert(await page.evaluate(()=>loadPanel()))};
 await page.goto(origin+'/config.html#panel');
 await page.waitForFunction(()=>document.querySelector('#pnPanel').value==='37');
 const select=get('#pnPanel'),flip=get('#pnRotation input[value="180"]'),save=get('#pnSavePanelBtn');
 assert(await get('#pnFinder').isVisible());
 assert.equal(await select.locator('option').count(),58);
 await page.evaluate(valid=>{
  const panel=document.querySelector('#pnPanel');
  for(const option of panel.options){
   panel.value=option.value;panel.dispatchEvent(new Event('change',{bubbles:true}));
   if(document.querySelector('#pnRotation').hidden===valid.includes(+option.value))throw Error('wrong orientation scope: '+option.value);
  }
 },small);
 await refresh({});
 await flip.check();assert(await get('#pnRefreshMode input[value=smart]').isChecked());
 await save.click();assert.equal(writes.length,0);
 accept=true;
 async function write(){
  const n=writes.length;
  await save.click();await page.waitForFunction(()=>!document.getElementById('pnSavePanelBtn').disabled);
  assert.equal(writes.length,n+1);
  const entry=writes.at(-1);assert.equal(entry.path,'/panel_config');return entry.data;
 }
 const saved=await write();
 assert.equal(saved.panel,37);assert.equal(saved.rotation,180);
 await refresh({rotation:180,pending_rotation:180});
 await select.selectOption('64',{force:true});
 assert(await flip.isHidden());
 const wide=await write();assert.equal(wide.panel,64);assert(!Object.hasOwn(wide,'rotation'));
 await refresh({panel:64,active_panel:64,pending_panel:64,rotation:0,pending_rotation:0});
 assert(await flip.isHidden());
 await select.selectOption('26',{force:true});assert(await flip.isVisible());
 await flip.check();const bw=await write();assert.equal(bw.panel,26);assert.equal(bw.rotation,180);
 await refresh({panel:39,active_panel:39,pending_panel:39});assert.equal(await select.inputValue(),'38');
 for(const patch of [{rotation:90},{pending_rotation:270},{rotation:undefined},{configuration_recovery_required:true}]){
  await refresh(patch);assert(await flip.isHidden());
 }
 await refresh({configuration_read_only_busy:true});assert(await flip.isDisabled());
 assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
 assert.deepEqual(errors,[]);
 await page.close();
 console.log('PASS',width,'all 58 models, nine orientations, 37/64/26 save payloads, recovery and ID39');
}
(async()=>{const browser=await chromium.launch();try{for(const width of [1366,390])await exercise(browser,width)}finally{await browser.close()}})().catch(e=>{console.error(e);process.exitCode=1});
