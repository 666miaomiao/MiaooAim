// Local-only portrait comparison; private source pixels are never committed.
const fs=require('node:fs'),path=require('node:path');
const sharp=require('sharp');
const P=require('../web/image_processor.js');require('../web/opendisplay_dither.js');
const input=process.argv[2];
if(!input)throw Error('Usage: node tools/ac073_illustration_compare.cjs INPUT [--blue]');
const blue=process.argv[3]==='--blue';
const width=800,height=480;
const profile={id:55,width,height,family:'e7',profileId:'ac073tc1-7c-v1',inks:['black','white','red','yellow','blue','green','orange']};
const regions={
  hair:(r,g,b,x,y)=>x>=320&&x<570&&y>=30&&y<185&&b-r>30&&b-g>12,
  coat:(r,g,b,x,y)=>x>=145&&x<435&&y>=285&&y<470&&Math.max(r,g,b)<65&&Math.min(r,g,b)>8&&Math.max(r,g,b)-Math.min(r,g,b)<=18,
  skin:(r,g,b,x,y)=>x>=360&&x<460&&y>=170&&y<300&&r>160&&r>g&&g>=b&&r-g<70,
  pink:(r,g,b)=>r>150&&r>g*1.3&&b>g*1.1&&r>b,
};
(async()=>{
  const meta=await sharp(input).metadata();
  if(meta.width!==1048||meta.height!==741)throw Error('Region masks are defined for the supplied 1048x741 portrait');
  const directory=path.resolve(blue?'output/ac073-blue-boost/final':'output/ac073-illustration/final');fs.mkdirSync(directory,{recursive:true});
  const raw=await sharp(input).resize(width,height,{fit:'contain',background:'#fff'})
    .flatten({background:'#fff'}).ensureAlpha().raw().toBuffer();
  const cases=blue?[
    ['fs-zero','ac073-spec-fs','natural',0],['fs-blue60','ac073-spec-fs','natural',60],['fs-blue100','ac073-spec-fs','natural',100],
    ['clean-zero','ac073-spec-atkinson','lowNoise',0],['clean-blue60','ac073-spec-atkinson','lowNoise',60]
  ]:[['fs-natural','ac073-spec-fs','natural',0],['atkinson-clean','ac073-spec-atkinson','lowNoise',0]];
  const palette=P.profilePalette(profile),report={fit:'contain',reference:'Nominal optical model, not measured panel calibration',cases:[]};
  for(const [name,algorithm,preset,blueBoost] of cases){
    const params={...P.el073Preset(profile,preset,algorithm),blueBoost},start=performance.now();
    const im=P.processProfile({width,height,data:new Uint8ClampedArray(raw)},profile,params);
    const stats={name,algorithmRevision:P.algorithmRevision(profile,params),milliseconds:performance.now()-start,params,regions:{}};
    for(const [region,filter] of Object.entries(regions)){
      const counts=palette.map(()=>0),linear=[0,0,0];let pixels=0;
      const optical=P.appearancePalette(profile,params);
      for(let y=0;y<height;y++)for(let x=0;x<width;x++){
        const q=(y*width+x)*4;if(!filter(raw[q],raw[q+1],raw[q+2],x,y))continue;
        const ink=palette.findIndex(rgb=>rgb.every((v,c)=>im.data[q+c]===v));
        if(ink<0)throw Error('Non-native output ink');counts[ink]++;pixels++;
        for(let c=0;c<3;c++)linear[c]+=P.linear(optical[ink][c]);
      }
      if(!pixels)throw Error('Empty region; this is not the reference portrait');
      const mean=linear.map(v=>v/pixels);
      stats.regions[region]={pixels,inks:Object.fromEntries(counts.map((n,k)=>[profile.inks[k],+(100*n/pixels).toFixed(3)])),modelLuminance:.2126*mean[0]+.7152*mean[1]+.0722*mean[2]};
    }
    const modeled=P.appearancePreview(im,profile,params);
    for(const [label,data] of [['encoded',im.data],['reference',modeled.data]])
      await sharp(Buffer.from(data),{raw:{width,height,channels:4}}).png().toFile(path.join(directory,name+'-'+label+'.png'));
    report.cases.push(stats);
  }
  const displayed=blue?cases.slice(0,3):cases;
  await sharp({create:{width:width*displayed.length,height,channels:4,background:'#fff'}})
    .composite(displayed.map(([name],i)=>({input:path.join(directory,name+'-reference.png'),left:i*width,top:0})))
    .png().toFile(path.join(directory,'comparison.png'));
  fs.writeFileSync(path.join(directory,'metrics.json'),JSON.stringify(report,null,2)+'\n');
  console.log(JSON.stringify(report,null,2));
})().catch(error=>{console.error(error);process.exitCode=1;});
