const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const sharp=require('sharp');
const {hash}=require('./prepare.cjs');
(async()=>{
  const out=path.resolve(process.argv[2]),report=JSON.parse(fs.readFileSync(path.join(out,'report.json'),'utf8'));
  const C=await import('./core.mjs');
  for(const [name,entry]of Object.entries(report.sourceSnapshots))assert.equal(hash(fs.readFileSync(path.join(out,'baseline',name.replaceAll('/','__')))),entry.sha256);
  for(const [name,entry]of Object.entries(report.labSources))assert.equal(hash(fs.readFileSync(path.join(out,'baseline','lab',name))),entry.sha256);
  for(const r of report.results){
    const file=path.join(out,'images',r.file),reference=path.join(out,'images',r.appearance);
    assert.equal(hash(fs.readFileSync(file)),r.pngSHA256);assert.equal(hash(fs.readFileSync(reference)),r.referenceSHA256);
    const {data,info}=await sharp(file).ensureAlpha().raw().toBuffer({resolveWithObject:true});
    assert.equal(info.width,800);assert.equal(info.height,480);
    const indices=C.nativeIndices({width:info.width,height:info.height,data:new Uint8ClampedArray(data)});
    assert(indices,'Only native inks allowed');assert.equal(hash(indices),r.hash);
    const actual=await sharp(reference).ensureAlpha().raw().toBuffer();
    assert.deepEqual(actual,Buffer.from(C.renderIndices(indices,report.referencePalette)));
    assert.equal(Object.values(r.usage).reduce((a,b)=>a+b,0),800*480);
  }
  console.log(JSON.stringify({verifiedResults:report.results.length,sourceSnapshots:true,nativePalette:true,referenceMapping:true}));
})().catch(e=>{console.error(e);process.exitCode=1;});
