// Local-only visual comparison. Input photographs must not be committed.
const fs=require('node:fs'),path=require('node:path');
const sharp=require('sharp');
const P=require('../web/image_processor.js');
const input=process.argv[2],output=path.resolve(process.argv[3]||'output/ac073-quality');
if(!input)throw Error('Usage: node tools/ac073_quality_compare.cjs INPUT [OUTPUT]');
(async()=>{
  fs.mkdirSync(output,{recursive:true});
  const width=800,height=480;
  // Matches the user's selected stretch composition; this does not change UI defaults.
  const original=await sharp(input).resize(width,height,{fit:'fill'}).flatten({background:'#fff'}).ensureAlpha().raw().toBuffer();
  const profile={id:55,width,height,family:'e7',profileId:'ac073tc1-7c-v1',inks:['black','white','red','yellow','blue','green','orange']};
  const legacy={...profile,family:'e6',profileId:'e6-p730010-compat-v1',inks:profile.inks.slice(0,6)};
  const data={original,before:P.processProfile({width,height,data:new Uint8ClampedArray(original)},legacy).data,
    after:P.processProfile({width,height,data:new Uint8ClampedArray(original)},profile).data};
  for(const [name,pixels] of Object.entries(data))
    await sharp(Buffer.from(pixels),{raw:{width,height,channels:4}}).png().toFile(path.join(output,name+'.png'));
  const regions={background:[70,55,105,105],skin:[290,330,20,20],purple:[245,270,20,20]};
  const report={width,height,composition:'stretch (same for both)',profiles:[legacy.profileId,profile.profileId],regions:{}};
  for(const [name,[x,y,w,h]] of Object.entries(regions)){
    const stats={bounds:[x,y,w,h]};
    for(const [label,pixels] of Object.entries(data)){
      const sum=[0,0,0];let chromatic=0;
      for(let yy=y;yy<y+h;++yy)for(let xx=x;xx<x+w;++xx){
        const i=(yy*width+xx)*4,rgb=Array.from(pixels.subarray(i,i+3));
        rgb.forEach((v,c)=>sum[c]+=v);
        if(Math.max(...rgb)!==Math.min(...rgb))chromatic++;
      }
      stats[label]={mean:sum.map(v=>v/(w*h)),chromaticPercent:100*chromatic/(w*h)};
    }
    for(const label of ['before','after'])stats[label].meanRgbError=Math.hypot(...stats[label].mean.map((v,c)=>v-stats.original.mean[c]));
    report.regions[name]=stats;
  }
  fs.writeFileSync(path.join(output,'metrics.json'),JSON.stringify(report,null,2)+'\n');
  console.log(JSON.stringify(report,null,2));
})().catch(e=>{console.error(e);process.exitCode=1;});
