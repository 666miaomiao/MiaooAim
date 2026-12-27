const fs=require('node:fs'),path=require('node:path'),os=require('node:os');
const {Worker}=require('node:worker_threads');
const {parseArgs}=require('node:util');
const {prepare,root,cache,hash}=require('./prepare.cjs');
const sharp=require('sharp');
const {writeReport}=require('./report.cjs');
function runJob(image,candidate,entries,iterations){
  return new Promise((resolve,reject)=>{
    const data=image.data.slice(),rssBefore=process.memoryUsage().rss;
    const worker=new Worker(path.join(__dirname,'worker.cjs'),{workerData:{width:image.width,height:image.height,pixels:data.buffer,candidate,entries,iterations},transferList:[data.buffer],resourceLimits:{maxOldGenerationSizeMb:128}});
    let peak=rssBefore,settled=false;
    const sample=setInterval(()=>{peak=Math.max(peak,process.memoryUsage().rss);},20);
    const finish=async(error,result)=>{
      if(settled)return;settled=true;clearInterval(sample);clearTimeout(timer);await worker.terminate();
      if(error)reject(error);else resolve({...result,processRssBefore:rssBefore,processRssSampledPeak:peak});
    };
    const timer=setTimeout(()=>finish(Error('Candidate exceeded 60-second lab deadline')),60000);
    worker.once('message',r=>finish(r.error?Error(r.error):null,r));
    worker.once('error',e=>finish(e));
    worker.once('exit',code=>{if(!settled)finish(Error('Worker exited before result: '+code));});
  });
}
async function main(){
  const {values}=parseArgs({options:{input:{type:'string'},out:{type:'string'},'shipped-package':{type:'string'},iterations:{type:'string',default:'3'}}});
  const iterations=Number(values.iterations);if(!Number.isInteger(iterations)||iterations<1||iterations>10)throw Error('iterations must be 1..10');
  const dependencies=await prepare(),core=await import('./core.mjs'),{fixtures}=await import('./fixtures.mjs');
  const out=path.resolve(values.out||path.join(cache,'runs',new Date().toISOString().replace(/[:.]/g,'-')));
  if(fs.existsSync(out))throw Error('Refusing to overwrite run: '+out);
  fs.mkdirSync(path.join(out,'baseline','lab'),{recursive:true});fs.mkdirSync(path.join(out,'images'));
  const labSources={};
  for(const name of ['dependencies.json','prepare.cjs','core.mjs','fixtures.mjs','worker.cjs','run.cjs','report.cjs']){
    const bytes=fs.readFileSync(path.join(__dirname,name));labSources[name]={bytes:bytes.length,sha256:hash(bytes)};fs.writeFileSync(path.join(out,'baseline','lab',name),bytes);
  }
  const sourceFiles=['web/image_processor.js','web/index.html','main/image_convert.c','main/epd_stub.c','main/epd.h'];
  function collectEpd(dir){for(const item of fs.readdirSync(path.join(root,dir),{withFileTypes:true})){const name=dir+'/'+item.name;if(item.isDirectory())collectEpd(name);else if(/\.(inc|h)$/.test(item.name))sourceFiles.push(name);}}
  collectEpd('main/epd');sourceFiles.push('config/panels.json');sourceFiles.sort();
  const snapshots={};
  for(const name of sourceFiles){const bytes=fs.readFileSync(path.join(root,name));snapshots[name]={bytes:bytes.length,sha256:hash(bytes)};fs.writeFileSync(path.join(out,'baseline',name.replaceAll('/','__')),bytes);}
  const baselineEntry=path.join(out,'baseline','processor.cjs');fs.copyFileSync(path.join(root,'web/image_processor.js'),baselineEntry);
  const entries={baseline:baselineEntry,...Object.fromEntries(Object.entries(dependencies.packages).map(([k,v])=>[k,path.join(v.packageRoot,v.commonjs)]))};
  let shipped=null;
  if(values['shipped-package']){
    const base=path.resolve(values['shipped-package']);
    const manifest=JSON.parse(fs.readFileSync(path.join(base,'manifest.json'),'utf8'));
    const app=fs.readFileSync(path.join(base,'application.bin'));
    if(hash(app)!==manifest.segments['application.bin'].sha256)throw Error('Shipped package checksum mismatch');
    shipped={version:manifest.version,applicationSHA256:hash(app),layout:manifest.layout};
    fs.copyFileSync(path.join(base,'manifest.json'),path.join(out,'baseline','shipped-manifest.json'));
  }
  const images=fixtures();
  if(values.input){
    const input=path.resolve(values.input),original=fs.readFileSync(input);
    if(original.length>32*1024*1024)throw Error('Input file too large');
    const data=await sharp(original,{limitInputPixels:16000000}).rotate().toColourspace('srgb').resize(800,480,{fit:'contain',background:'#fff'}).flatten({background:'#fff'}).ensureAlpha().raw().toBuffer();
    images.unshift({name:'user-image',width:800,height:480,data:new Uint8ClampedArray(data),sourceSHA256:hash(original)});
  }
  const report={schema:1,createdAt:new Date().toISOString(),environment:{node:process.version,os:os.platform(),cpu:os.cpus()[0]?.model},
    physicalCalibration:false,sourceSnapshots:snapshots,labSources,shippedReference:shipped,baselineNote:'Current dirty-worktree snapshot; saturation prototype is unshipped. Natural uses 100%.',
    dependencies,candidates:core.PROFILES,referencePalette:core.REFERENCE,nativePalette:core.NATIVE,results:[],inputs:[]};
  const save=async(data,name)=>{await sharp(Buffer.from(data),{raw:{width:800,height:480,channels:4}}).png().toFile(path.join(out,'images',name));};
  for(const image of images){
    const inputFile=image.name+'-source.png';await save(image.data,inputFile);
    report.inputs.push({name:image.name,file:inputFile,width:800,height:480,rgbaSHA256:hash(image.data),sourceSHA256:image.sourceSHA256});
    for(const candidate of core.PROFILES){
      const result=await runJob(image,candidate.id,entries,iterations);
      const indices=new Uint8Array(result.indices);
      if(indices.length!==800*480)throw Error('Wrong result length');
      const native=core.renderIndices(indices),reference=core.renderIndices(indices,core.REFERENCE);
      const file=image.name+'--'+candidate.id+'.png',appearance=image.name+'--'+candidate.id+'--reference.png';
      await save(native,file);await save(reference,appearance);
      const usage=Object.fromEntries(core.NAMES.map(n=>[n,0]));for(const i of indices)usage[core.NAMES[i]]++;
      delete result.indices;
      const sorted=[...result.times].sort((a,b)=>a-b);
      report.results.push({input:image.name,candidate:candidate.id,...result,medianMs:sorted[Math.floor(sorted.length/2)],file,appearance,usage,pngSHA256:hash(fs.readFileSync(path.join(out,'images',file))),referenceSHA256:hash(fs.readFileSync(path.join(out,'images',appearance))),pngBytes:fs.statSync(path.join(out,'images',file)).size});
      console.log(image.name+' / '+candidate.id+': '+sorted[Math.floor(sorted.length/2)].toFixed(1)+' ms'+(result.passthrough?' (native passthrough)':''));
    }
  }
  for(const name of sourceFiles)if(hash(fs.readFileSync(path.join(root,name)))!==snapshots[name].sha256)throw Error('Production source changed during run');
  for(const [name,entry]of Object.entries(labSources))if(hash(fs.readFileSync(path.join(__dirname,name)))!==entry.sha256)throw Error('Lab source changed during run');
  fs.writeFileSync(path.join(out,'report.json'),JSON.stringify(report,null,2)+'\n');
  writeReport(out,report);
  console.log(JSON.stringify({output:out,results:report.results.length,physicalCalibration:false,productionChanged:false}));
}
module.exports={runJob};
if(require.main===module)main().catch(e=>{console.error(e);process.exitCode=1;});
