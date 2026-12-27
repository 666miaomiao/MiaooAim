// Local visual comparison only. Private inputs and outputs stay outside source control.
const fs=require('node:fs'),path=require('node:path');
const sharp=require('sharp');
const P=require('../web/image_processor.js');
require('../web/opendisplay_dither.js');
if(!process.argv[2])throw Error('Usage: node tools/ac057_color_compare.cjs INPUT');
(async()=>{
  const out=path.resolve('output/ac057-color');fs.mkdirSync(out,{recursive:true});
  const width=600,height=448,profile={id:58,width,height,family:'e7',profileId:'ac057tc1-7c-v1',inks:['black','white','red','yellow','blue','green','orange']};
  const raw=await sharp(process.argv[2]).rotate().resize(width,height,{fit:'cover'}).flatten({background:'#fff'}).ensureAlpha().raw().toBuffer();
  const spec={el073Algorithm:'ac057-spec-fs'},report={width,height,fit:'cover',assumption:'AC057TC1 final v1.0 typical Lab at 24 C; assumed D65, not measured panel calibration',opticalRgb:P.appearancePalette(profile,spec),results:{}};
  for(const algorithm of ['q4','ac057-spec-fs','ac057-spec-atkinson']){
    const start=performance.now(),im=P.processProfile({width,height,data:new Uint8ClampedArray(raw)},profile,{el073Algorithm:algorithm});
    const counts=Array(7).fill(0),palette=P.profilePalette(profile);
    for(let i=0;i<im.data.length;i+=4){const k=palette.findIndex(c=>c.every((v,j)=>v===im.data[i+j]));if(k<0)throw Error('Non-native ink');counts[k]++;}
    report.results[algorithm]={revision:P.algorithmRevision(profile,{el073Algorithm:algorithm}),ms:performance.now()-start,inks:Object.fromEntries(profile.inks.map((k,i)=>[k,counts[i]]))};
    await sharp(Buffer.from(im.data),{raw:{width,height,channels:4}}).png().toFile(path.join(out,algorithm+'-encoded.png'));
    // Use the same optical model for every result to keep the visual comparison fair.
    const appearance=P.appearancePreview(im,profile,spec);
    await sharp(Buffer.from(appearance.data),{raw:{width,height,channels:4}}).png().toFile(path.join(out,algorithm+'-reference.png'));
  }
  await sharp(raw,{raw:{width,height,channels:4}}).png().toFile(path.join(out,'source-600x448.png'));
  fs.writeFileSync(path.join(out,'report.json'),JSON.stringify(report,null,2)+'\n');console.log(JSON.stringify(report));
})().catch(error=>{console.error(error);process.exitCode=1;});
