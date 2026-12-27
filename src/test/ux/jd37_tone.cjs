// Live editor + real Web Worker. All requests are fulfilled in memory.
const {chromium}=require('playwright');
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const root=path.resolve(__dirname,'../..'), origin='http://127.0.0.1:47337';
const out=process.env.MSP_CHECK_OUTPUT||path.join(root,'output/playwright/jd37-tone');
const panel={panel:37,panel_width:400,panel_height:300,epd_ready:true,spiffs_ok:true,spiffs_total:3727601,spiffs_used:0,
  image_profile:{id:'jd79668-v1',color_type:'bwry',inks:['black','white','red','yellow'],jd37_tone16:true}};
const key='upload_editor_v4_panel_37';

async function exercise(browser){
  const page=await browser.newPage({viewport:{width:1440,height:900},locale:'zh-CN',serviceWorkers:'block'});
  page.setDefaultTimeout(10000);
  const errors=[],uploads=[];
  let status=panel;
  page.on('pageerror',e=>errors.push(e.message));
  await page.addInitScript(()=>localStorage.setItem('epd_onboard_done','1'));
  await page.route('**/*',async route=>{
    const req=route.request(),url=new URL(req.url()),name=url.pathname;
    if(url.origin!==origin){errors.push('external request');return route.abort();}
    if(req.method()!=='GET'){
      if(req.method()!=='POST'||name!=='/upload'){errors.push('unexpected write '+name);return route.abort();}
      uploads.push(req.postDataBuffer());
      return route.fulfill({json:{ok:true,saved:true}});
    }
    if(name==='/status')return route.fulfill({json:status});
    if(name==='/images')return route.fulfill({json:{items:[],count:0,free_bytes:3000000,total_bytes:3727601}});
    if(name==='/favicon.ico')return route.fulfill({status:204});
    if(/^\/[\w.-]+\.(html|js|css|png)$/.test(name)&&fs.existsSync(root+'/web'+name))return route.fulfill({path:root+'/web'+name});
    return route.fulfill({status:404});
  });
  const ready=()=>page.waitForFunction(()=>Workspace.image&&!Workspace.loading&&Workspace.ready===Workspace.revision&&!Workspace.error);
  const frame=()=>page.evaluate(()=>Workspace.frame.toDataURL());
  const slider=page.locator('#param-dither');
  const backdrop=page.locator('#cleanBackdrop');
  const option=name=>page.locator('[data-tone-pattern="'+name+'"]');
  const choose=async name=>{await option(name).click();await ready();};
  const uploadPreview=async expected=>{
    const count=uploads.length;
    await page.click('#upload');
    await page.waitForFunction(()=>!Workspace.busy&&!Workspace.encoding);
    assert.equal(uploads.length,count+1);
    const bytes=uploads.at(-1);
    assert.equal(bytes.subarray(33,47).toString('hex'),'000000026d73504703015928d08a');
    assert(Buffer.concat([bytes.subarray(0,33),bytes.subarray(47)])
      .equals(Buffer.from(expected.split(',')[1],'base64')),'saved pixels must match preview');
  };
  const activate=async()=>{await page.locator('#f').setInputFiles(input);await ready();};
  const load=async settings=>{
    if(settings)await page.evaluate(([k,v])=>localStorage.setItem(k,JSON.stringify(v)),[key,settings]);
    await page.reload();await activate();
  };
  await page.goto(origin+'/index.html');
  const png=await page.evaluate(()=>{
    const c=document.createElement('canvas');c.width=400;c.height=300;
    const ctx=c.getContext('2d');
    for(const [i,colors] of [['#000','#fff'],['#73352b','#ffd6ac'],['#ac2416','#fbc43f']].entries()){
      const g=ctx.createLinearGradient(0,0,400,0);
      g.addColorStop(0,colors[0]);g.addColorStop(1,colors[1]);ctx.fillStyle=g;ctx.fillRect(0,i*100,400,100);
    }
    return c.toDataURL().split(',')[1];
  });
  const input={name:'gradients.png',mimeType:'image/png',buffer:Buffer.from(png,'base64')};
  await activate();
  assert(await page.evaluate(()=>!!Workspace.worker&&!Workspace.failedWorker));
  assert.equal(await option('soft').getAttribute('aria-pressed'),'true');
  const firstFrame=await frame();
  await choose('adaptive16');
  assert.equal(await option('adaptive16').getAttribute('aria-pressed'),'true');
  assert.equal(await slider.inputValue(),'80');
  const adaptive=await frame();
  for(const [width,height] of [[320,568],[390,844],[1440,900]]){
    await page.setViewportSize({width,height});
    await page.locator('#tone16Choices').scrollIntoViewIfNeeded();
    assert(await page.locator('#tone16Controls').evaluate(section=>{
      const box=section.getBoundingClientRect();
      return section.scrollWidth<=section.clientWidth+1&&box.left>=-1&&box.right<=innerWidth+1&&
        [...section.querySelectorAll('button')].every(b=>b.scrollWidth<=b.clientWidth+1);
    }),'controls overflow at '+width);
    await page.screenshot({path:path.join(out,'tone16-'+width+'.png'),animations:'disabled'});
  }
  await choose('soft');
  const pure=await frame();
  assert.equal(firstFrame,pure);
  assert(pure!==adaptive,'expected quantized gradients to change');
  assert(await slider.isHidden());
  await page.click('#undo');await ready();assert.equal(await frame(),adaptive);
  await page.click('#redo');await ready();assert.equal(await frame(),pure);
  await choose('adaptive16');
  await slider.press('Home');await ready();
  assert.equal(await frame(),pure,'0% must match native output byte for byte');
  await slider.press('End');await ready();assert.equal(await slider.inputValue(),'160');
  await page.click('[data-reset=dither]');await ready();assert.equal(await frame(),adaptive);
  await slider.press('ArrowLeft');await ready();
  await load();assert.equal(await slider.inputValue(),'79');
  await page.click('#resetTab');await ready();assert.equal(await frame(),pure);
  await choose('portrait16');
  const portrait=await frame();
  assert(portrait!==adaptive&&portrait!==pure);
  const grain=page.locator('#param-grainSuppression');
  assert(await grain.isVisible());
  assert.equal(await grain.inputValue(),'100');
  await grain.press('Home');await ready();assert.notEqual(await frame(),portrait);
  await page.click('#undo');await ready();assert.equal(await frame(),portrait);
  await page.screenshot({path:path.join(out,'portrait-detail.png'),animations:'disabled'});
  await load();assert.equal(await frame(),portrait);
  assert.equal(await option('portrait16').getAttribute('aria-pressed'),'true');
  await slider.press('Home');await ready();assert.equal(await frame(),pure);
  assert(await backdrop.isDisabled());
  await page.click('[data-reset=dither]');await ready();assert.equal(await frame(),portrait);
  assert(await backdrop.isEnabled()&&!await backdrop.isChecked());
  const mock=await page.evaluate(()=>{
    const c=document.createElement('canvas');c.width=400;c.height=300;
    const ctx=c.getContext('2d');
    ctx.fillStyle='rgb(145,115,82)';ctx.fillRect(0,0,400,300);
    for(const [r,color] of [[85,'#353535'],[53,'#dba583']]){
      ctx.fillStyle=color;ctx.beginPath();ctx.arc(200,150,r,0,2*Math.PI);ctx.fill();
    }
    return c.toDataURL().split(',')[1];
  });
  const subject={name:'subject.png',mimeType:'image/png',buffer:Buffer.from(mock,'base64')};
  const replace=async file=>{await page.locator('#file').setInputFiles(file);await ready();};
  const pixels=()=>page.evaluate(()=>{
    const ctx=Workspace.frame.getContext('2d');
    return [16,130,200].map(x=>[...ctx.getImageData(x,150,1,1).data]);
  });
  await replace(subject);
  const before=await frame(),beforePixels=await pixels();
  await backdrop.check();await ready();
  const clean=await frame(),afterPixels=await pixels();
  assert.notEqual(before,clean);
  assert.deepEqual(afterPixels[0],[178,181,185,255]);
  assert.deepEqual(afterPixels.slice(1),beforePixels.slice(1),'subject pixels remain intact');
  assert(!await page.evaluate(k=>localStorage.getItem(k).includes('cleanBackdrop'),key));
  await page.click('#undo');await ready();assert(!await backdrop.isChecked());assert.equal(await frame(),before);
  await page.click('#redo');await ready();assert(await backdrop.isChecked());assert.equal(await frame(),clean);
  await page.click('#resetTab');await ready();assert(await backdrop.isHidden());
  await page.click('#undo');await ready();assert.equal(await frame(),clean);
  for(const [width,height] of [[320,568],[390,844],[1440,900]]){
    await page.setViewportSize({width,height});
    await backdrop.scrollIntoViewIfNeeded();
    assert(await page.locator('#cleanBackdropRow').evaluate(row=>{
      const box=row.getBoundingClientRect();
      return row.scrollWidth<=row.clientWidth+1&&box.left>=-1&&box.right<=innerWidth+1&&box.top>=0&&box.bottom<=innerHeight;
    }),'clean backdrop overflow at '+width);
    await page.screenshot({path:path.join(out,'clean-'+width+'.png'),animations:'disabled'});
  }
  await slider.press('Home');await ready();
  assert(await backdrop.isDisabled()&&!await backdrop.isChecked());
  await page.click('#undo');await ready();assert(await backdrop.isChecked());
  await uploadPreview(clean);
  await replace(subject);assert(!await backdrop.isChecked());assert.equal(await frame(),before);
  await backdrop.check();await ready();await replace(input);
  assert(!await backdrop.isChecked());assert.equal(await frame(),portrait);
  await backdrop.check();await ready();
  await load();assert(!await backdrop.isChecked());assert.equal(await frame(),portrait);
  await choose('adaptive16');
  assert(await backdrop.isHidden());
  assert(await grain.isHidden());
  await uploadPreview(adaptive);
  const legacy={version:4,profileId:'jd79668-v1',processorVersion:2,mode:'tone16',params:{tone16:{dotPattern:'soft',dither:100}}};
  await load(legacy);
  assert.equal(await option('soft').getAttribute('aria-pressed'),'true');
  assert.equal(await frame(),pure);
  await choose('adaptive16');assert.equal(await frame(),adaptive);
  await page.evaluate(()=>{Workspace.stop();Workspace.failedWorker=true;});
  await choose('portrait16');assert.equal(await frame(),portrait);
  await replace(subject);await backdrop.check();await ready();assert.equal(await frame(),clean);
  await replace(input);assert(!await backdrop.isChecked());
  await choose('soft');assert.equal(await frame(),pure);
  await choose('adaptive16');assert.equal(await frame(),adaptive);
  await page.click('[data-mode=color]');await ready();
  assert(await page.locator('#tone16Controls').isHidden());
  assert.equal(await page.locator('#advancedControls #param-dither').count(),1);
  assert.equal(await page.locator('#advancedControls #param-grainSuppression').count(),1);
  await load();assert.equal(await page.evaluate(()=>Workspace.state.mode),'color');
  await page.click('[data-mode=tone16]');await ready();
  await page.evaluate(()=>{
    ImageProcessor.algorithmRevision=()=> 'jd37-l04-tone16-v1';
    Workspace.request();
  });
  assert(await page.locator('#upload').isDisabled());
  assert.match(await page.evaluate(()=>Workspace.error),/版本不一致/);
  status={...panel,image_profile:{...panel.image_profile,jd37_tone16:false}};
  await load();
  assert(await page.locator('[data-mode=tone16]').isHidden());
  assert(await backdrop.isHidden());
  assert(await page.locator('#tone16Controls').isHidden());
  assert.equal(await page.locator('#pattern').inputValue(),'micro4');
  assert.deepEqual(errors,[]);
  await page.close();
}
(async()=>{
  fs.mkdirSync(out,{recursive:true});
  const browser=await chromium.launch();
  try{await exercise(browser);}finally{await browser.close();}
  console.log('PASS ID37 tone16 editor: native/adaptive/portrait, per-image backdrop, worker, fallback, legacy prefs, undo/reset, display size and marked PNG.');
})().catch(e=>{console.error(e);process.exitCode=1;});
