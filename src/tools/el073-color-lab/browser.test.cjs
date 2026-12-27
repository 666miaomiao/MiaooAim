const fs=require('node:fs'),path=require('node:path'),http=require('node:http'),assert=require('node:assert/strict');
const {pathToFileURL}=require('node:url');
const {chromium}=require('playwright');
const {prepare,root,cache,hash}=require('./prepare.cjs');
(async()=>{
  const dependencies=await prepare(),C=await import('./core.mjs'),F=await import('./fixtures.mjs');
  const libraries={baseline:require(path.join(root,'web/image_processor.js')),...Object.fromEntries(Object.entries(dependencies.packages).map(([key,v])=>[key,require(path.join(v.packageRoot,v.commonjs))]))};
  const routes={
    '/core.mjs':path.join(__dirname,'core.mjs'),'/fixtures.mjs':path.join(__dirname,'fixtures.mjs'),
    '/baseline.js':path.join(root,'web/image_processor.js'),
    '/opendisplay.mjs':path.join(dependencies.packages.opendisplay.packageRoot,dependencies.packages.opendisplay.module),
    '/epdoptimize.mjs':path.join(dependencies.packages.epdoptimize.packageRoot,dependencies.packages.epdoptimize.module)
  };
  const worker=`import * as O from '/opendisplay.mjs';import * as E from '/epdoptimize.mjs';import '/baseline.js';import {processCandidate} from '/core.mjs';
    self.onmessage=async({data:d})=>{try{const r=await processCandidate({...d.image,data:new Uint8ClampedArray(d.image.data)},d.id,{baseline:self.ImageProcessor,opendisplay:O,epdoptimize:E},{canvasFactory:im=>{const c=new OffscreenCanvas(im.width,im.height);c.getContext('2d').putImageData(new ImageData(im.data,im.width,im.height),0,0);return c;}});postMessage({indices:r.indices},[r.indices.buffer]);}catch(e){postMessage({error:e.message});}};`;
  const server=http.createServer((req,res)=>{
    if(req.method!=='GET'){res.writeHead(405);return res.end();}
    if(req.url==='/'){res.setHeader('Content-Type','text/html');return res.end('<!doctype html><title>EL073TF1 isolated browser test</title>');}
    res.setHeader('Content-Type','text/javascript');
    if(req.url==='/worker.mjs')return res.end(worker);
    const file=routes[req.url];if(!file){res.writeHead(404);return res.end();}res.end(fs.readFileSync(file));
  });
  await new Promise(resolve=>server.listen(0,'127.0.0.1',resolve));
  const base='http://127.0.0.1:'+server.address().port;
  let browser;
  try{
    browser=await chromium.launch({headless:true});
    const page=await browser.newPage(),external=[];
    await page.route('**/*',route=>{if(!route.request().url().startsWith(base+'/')){external.push(route.request().url());return route.abort();}return route.continue();});
    await page.goto(base);await page.evaluate(()=>{window.labWorker=new Worker('/worker.mjs',{type:'module'});});
    const tests=[];
    for(const input of [F.fixtures(64,48)[1],F.fixtures(800,480)[2]])for(const p of C.PROFILES){
      const expected=await C.processCandidate(input,p.id,libraries);
      const actual=await page.evaluate(async({id,image})=>new Promise((resolve,reject)=>{
        const timer=setTimeout(()=>reject(Error('Browser worker timeout')),60000);
        labWorker.onmessage=({data:r})=>{clearTimeout(timer);if(r.error)reject(Error(r.error));else resolve(Array.from(r.indices));};
        labWorker.onerror=e=>{clearTimeout(timer);reject(Error(e.message));};
        labWorker.postMessage({id,image});
      }),{id:p.id,image:{width:input.width,height:input.height,data:Array.from(input.data)}});
      assert.equal(hash(Uint8Array.from(actual)),hash(expected.indices),p.id+' '+input.width);
      tests.push({candidate:p.id,width:input.width,pixelParity:true});
    }
    assert.deepEqual(external,[]);await page.evaluate(()=>labWorker.terminate());
    const reportPath=process.argv[2];
    if(reportPath){
      await page.unrouteAll();await page.goto(pathToFileURL(path.resolve(reportPath)).href);
      for(const width of [1440,390]){
        await page.setViewportSize({width,height:900});
        await page.locator('#view').selectOption('reference');await page.locator('#input').selectOption('mixed-patches');
        await page.evaluate(async()=>{await Promise.all([...document.querySelectorAll('article:not([hidden]) img')].map(im=>im.decode()));});
        assert.equal(await page.locator('article:visible').count(),C.PROFILES.length);
        assert.equal(await page.evaluate(()=>document.documentElement.scrollWidth>innerWidth),false);
        await page.locator('#view').selectOption('native');await page.locator('#input').selectOption('user-image');
        await page.evaluate(async()=>{await Promise.all([...document.querySelectorAll('article:not([hidden]) img')].map(im=>im.decode()));});
        await page.screenshot({path:path.join(path.dirname(path.resolve(reportPath)),'browser-'+width+'.png'),fullPage:true});
      }
    }
    fs.writeFileSync(path.join(cache,'browser-test.json'),JSON.stringify({tests,externalRequests:external,realOffscreenCanvas:true},null,2)+'\n');
    console.log(JSON.stringify({pixelParityTests:tests.length,externalRequests:external.length,realOffscreenCanvas:true}));
  }finally{if(browser)await browser.close();await new Promise(resolve=>server.close(resolve));}
})().catch(e=>{console.error(e);process.exitCode=1;});
