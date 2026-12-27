// Software model comparison only. Private input stays local and outputs are ignored.
const fs=require('node:fs'),path=require('node:path');
const sharp=require('sharp');
const P=require('../web/image_processor.js');
require('../web/opendisplay_dither.js');
const input=process.argv[2];
if(!input)throw Error('Usage: node tools/ac073_reference_compare.cjs INPUT');
(async()=>{
  const directory=path.resolve('output/ac073-reference');fs.mkdirSync(directory,{recursive:true});
  const width=800,height=480,raw=await sharp(input).resize(width,height,{fit:'contain',background:'#fff'})
    .flatten({background:'#fff'}).ensureAlpha().raw().toBuffer();
  const profile={id:55,width,height,family:'e7',profileId:'ac073tc1-7c-v1',inks:['black','white','red','yellow','blue','green','orange']};
  const spec={el073Algorithm:'ac073-spec-fs'};
  const report={reference:'AC073TC1 typical Lab at 24 C, assumed D65, not measured calibration',fit:'contain',
    algorithmRevision:P.algorithmRevision(profile,spec),
    opticalRgb:P.appearancePalette(profile,spec),sampleRgb:[123,153,207],results:{}};
  for(const [name,params] of [['q4',{}],['spec',spec]]){
    const start=performance.now();
    const im=P.processProfile({width,height,data:new Uint8ClampedArray(raw)},profile,params);
    const elapsed=performance.now()-start;
    await sharp(Buffer.from(im.data),{raw:{width,height,channels:4}}).png().toFile(path.join(directory,name+'-encoded.png'));
    const reference=P.appearancePreview(im,profile,spec);
    await sharp(Buffer.from(reference.data),{raw:{width,height,channels:4}}).png().toFile(path.join(directory,name+'-reference.png'));
    const w=128,h=128,sample={width:w,height:h,data:new Uint8ClampedArray(w*h*4)};
    for(let i=0;i<sample.data.length;i+=4)sample.data.set([...report.sampleRgb,255],i);
    const result=P.processProfile(sample,{...profile,width:w,height:h},params);
    const palette=P.profilePalette(profile),counts=palette.map(()=>0);
    for(let i=0;i<result.data.length;i+=4){
      const k=palette.findIndex(c=>c.every((v,j)=>v===result.data[i+j]));
      if(k<0)throw Error('Non-native output color');counts[k]++;
    }
    report.results[name]={milliseconds:elapsed,coverage:Object.fromEntries(profile.inks.map((ink,i)=>[ink,100*counts[i]/(w*h)]))};
  }
  fs.writeFileSync(path.join(directory,'metrics.json'),JSON.stringify(report,null,2)+'\n');
  console.log(JSON.stringify(report,null,2));
})().catch(e=>{console.error(e);process.exitCode=1;});
