// Local private-image evaluation; writes only to the ignored output directory.
const fs=require('node:fs'),path=require('node:path');
const sharp=require('sharp');
const P=require('../web/image_processor.js');
require('../web/opendisplay_dither.js');
const input=process.argv[2],directory=path.resolve('output/ac073-noise');
if(!input)throw Error('Usage: node tools/ac073_noise_compare.cjs INPUT');
(async()=>{
  fs.mkdirSync(directory,{recursive:true});
  const width=800,height=480;
  const raw=await sharp(input).resize(width,height,{fit:'contain',background:'#fff'})
    .flatten({background:'#fff'}).ensureAlpha().raw().toBuffer();
  const profile={id:55,width,height,family:'e7',profileId:'ac073tc1-7c-v1',
    inks:['black','white','red','yellow','blue','green','orange']};
  const cases={natural:P.el073Preset(profile,'natural'),cleanFs:P.el073Preset(profile,'lowNoise'),
    cleanAtkinson:P.el073Preset(profile,'lowNoise','opendisplay-atkinson')};
  const report={width,height,fit:'contain',regions:{paperLeft:[40,40,220,220],paperRight:[620,50,140,220],skin:[360,300,30,35]},cases:{}};
  await sharp(raw,{raw:{width,height,channels:4}}).png().toFile(path.join(directory,'source.png'));
  for(const [name,params] of Object.entries(cases)){
    const start=performance.now();
    const output=P.processProfile({width,height,data:new Uint8ClampedArray(raw)},profile,params);
    const data=Buffer.from(output.data),sample={params,milliseconds:performance.now()-start,regions:{}};
    await sharp(data,{raw:{width,height,channels:4}}).png().toFile(path.join(directory,name+'.png'));
    for(const [region,[x,y,w,h]] of Object.entries(report.regions)){
      let nonwhite=0,chromatic=0;const original=[0,0,0],mean=[0,0,0];
      for(let yy=y;yy<y+h;yy++)for(let xx=x;xx<x+w;xx++){
        const p=(yy*width+xx)*4,rgb=[...data.subarray(p,p+3)];
        nonwhite+=rgb.some(v=>v!==255);chromatic+=Math.max(...rgb)!==Math.min(...rgb);
        for(let c=0;c<3;c++){original[c]+=raw[p+c];mean[c]+=rgb[c];}
      }
      original.forEach((v,c)=>original[c]=v/(w*h));mean.forEach((v,c)=>mean[c]=v/(w*h));
      sample.regions[region]={nonwhitePercent:100*nonwhite/(w*h),chromaticPercent:100*chromatic/(w*h),sourceMean:original,outputMean:mean,
        meanRgbError:Math.hypot(...mean.map((v,c)=>v-original[c]))};
    }
    report.cases[name]=sample;
  }
  fs.writeFileSync(path.join(directory,'metrics.json'),JSON.stringify(report,null,2)+'\n');
  console.log(JSON.stringify(report,null,2));
})().catch(e=>{console.error(e);process.exitCode=1;});
