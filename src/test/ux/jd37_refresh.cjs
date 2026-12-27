// Local-only browser checks for the JD79668 L04 refresh preference.
const assert=require('node:assert/strict');
const path=require('node:path'),fs=require('node:fs');
const {chromium}=require('playwright');
const root=path.resolve(__dirname,'../..'),origin='http://127.0.0.1:47943';
const out=path.join(root,'output/playwright/jd37-refresh');
const defaults={panel:37,active_panel:37,pending_panel:37,width:400,height:300,busy_idle:1,
  pending_busy_idle:1,has_red:true,has_yellow:true,edition:'msp42',jd37_smart_supported:true,jd37_smart:false};
const fixtures={'/status':{epd_ready:true},'/wifi_status':{},'/power_config':{},
  '/version':{version:'test'},'/welcome_config':{},'/auth_config':{},'/cpu_config':{},'/ui_color_config':{}};
async function run(browser,width){
  const p=await browser.newPage({viewport:{width,height:960},hasTouch:width<500,isMobile:width<500,serviceWorkers:'block'});
  p.setDefaultTimeout(6000);
  const posted=[],errors=[];
  let panel={...defaults},reply,delay;
  p.on('pageerror',e=>errors.push(e.message));
  p.on('dialog',d=>{errors.push(d.type());return d.dismiss()});
  await p.route('**/*',async r=>{
    const req=r.request(),url=new URL(req.url()),key=url.pathname;
    if(url.origin!==origin)return r.abort();
    if(req.method()==='POST'){
      const value=req.postDataJSON();
      posted.push([key,value]);
      const wait=delay;
      const result=reply||{json:{ok:true,...value}};
      if(wait)await wait;
      return r.fulfill(result);
    }
    if(key==='/panel_config')return r.fulfill({json:panel});
    if(fixtures[key])return r.fulfill({json:fixtures[key]});
    if(/^\/[\w.-]+\.(html|css|js|png)$/.test(key)&&fs.existsSync(root+'/web'+key))return r.fulfill({path:root+'/web'+key});
    return r.fulfill({status:404,json:{}});
  });
  const el=id=>p.locator('#'+id), group=el('pnRefreshMode'),note=el('pnRefreshNote');
  const full=group.getByRole('radio',{name:'标准全刷'}),smart=group.getByRole('radio',{name:'智能刷新'});
  const choose=async text=>{
    const option=group.locator('label').filter({hasText:text});
    if(width<500)await option.tap();else await option.click();
  };
  const reload=async patch=>{
    panel={...defaults,...patch};
    assert.equal(await p.evaluate(()=>loadPanel()),true);
  };
  await p.goto(origin+'/config.html#panel');
  await group.waitFor();
  await p.locator('#pnRefreshMode input:enabled').first().waitFor();
  assert(await full.isChecked());
  assert.equal(posted.length,0);
  let release;
  delay=new Promise(resolve=>{release=resolve});
  await choose('智能刷新');
  await note.getByText('保存中…').waitFor();
  assert(await smart.isDisabled()&&await el('pnSavePanelBtn').isDisabled()&&await el('pnPanel').isDisabled());
  assert.equal(await p.evaluate(()=>loadPanel()),false);
  delay=null;release();
  await note.getByText('已保存，无需重启').waitFor();
  assert(await smart.isChecked()&&await full.isEnabled());
  assert.deepEqual(posted,[['/panel_config',{jd37_smart:true}]]);
  await choose('智能刷新');
  assert.equal(posted.length,1);
  await reload({jd37_smart:true});
  assert(await smart.isChecked());
  assert(await p.evaluate(()=>document.documentElement.scrollWidth<=innerWidth+1));
  await el('panel').screenshot({path:path.join(out,'panel-'+width+'.png')});
  reply={status:409,json:{ok:false,msg:'设备忙'}};
  await choose('标准全刷');
  await note.getByText(/未保存/).waitFor();
  assert(await smart.isChecked()&&await full.isEnabled());
  reply=null;
  await choose('标准全刷');
  await note.getByText('已保存，无需重启').waitFor();
  assert(await full.isChecked());
  assert.deepEqual(posted.slice(1),Array(2).fill(['/panel_config',{jd37_smart:false}]));
  await el('pnPanel').selectOption('26');
  assert(await group.isHidden());
  await el('pnPanel').selectOption('37');
  assert(await group.isVisible());
  for(const patch of [{jd37_smart_supported:undefined,jd37_smart:undefined},{jd37_smart:'false'},{jd37_smart_supported:false},
     {pending_panel:26},{active_panel:26},{reboot_required:true},{reboot_scheduled:true},{configuration_recovery_required:true}]){
    await reload(patch);
    assert(await group.isHidden(),JSON.stringify(patch));
  }
  await reload({configuration_read_only_busy:true});
  assert(await smart.isDisabled());
  await reload({});
  assert.equal(posted.length,3);
  reply={json:{ok:true}};
  await choose('智能刷新');
  await note.getByText(/设备未确认/).waitFor();
  assert(await full.isChecked());
  reply=null;
  // A delayed write from the previous page must not overwrite a restored page's fresh read.
  delay=new Promise(resolve=>{release=resolve});
  const pending=p.waitForResponse(r=>r.url()===origin+'/panel_config'&&r.request().method()==='POST');
  await choose('智能刷新');
  await note.getByText('保存中…').waitFor();
  await p.evaluate(()=>{
    window.dispatchEvent(new PageTransitionEvent('pagehide',{persisted:true}));
    window.dispatchEvent(new PageTransitionEvent('pageshow',{persisted:true}));
  });
  await p.locator('#pnRefreshMode input:enabled').first().waitFor();
  release(); await (await pending).finished();
  await p.evaluate(()=>new Promise(requestAnimationFrame));
  assert(await full.isChecked());
  assert.deepEqual(errors,[]);
  await p.close();
}
(async()=>{
  fs.mkdirSync(out,{recursive:true});
  const browser=await chromium.launch({headless:true});
  try{for(const w of [1366,390,320])await run(browser,w)}finally{await browser.close()}
  console.log('PASS JD37 refresh preference, desktop/mobile, availability, failure, navigation and payload isolation.');
})().catch(e=>{console.error(e);process.exitCode=1});
