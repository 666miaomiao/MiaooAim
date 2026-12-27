// Exact-palette diagnostics, not an image-generation API or physical color profile.
const fs=require('node:fs'),path=require('node:path');
const sharp=require('sharp');
const P=require('../web/image_processor.js');
const source=process.argv[2],out=path.resolve(process.argv[3]||'output/el073tf1-color');
if(!source)throw Error('Usage: node tools/el073_color_preview.cjs <local image> [output directory]');
const w=800,h=480,inks=['black','white','red','yellow','blue','green'];
const profile={id:54,width:w,height:h,family:'e6',profileId:'e6-el073tf1-v1',inks};
async function png(data,name){await sharp(Buffer.from(data),{raw:{width:w,height:h,channels:4}}).png().toFile(path.join(out,name));}
(async()=>{
  fs.mkdirSync(out,{recursive:true});
  const data=await sharp(source).resize(w,h,{fit:'contain',background:'#fff'}).flatten({background:'#fff'}).ensureAlpha().raw().toBuffer();
  await png(data,'source.png');
  const preview=P.processProfile({width:w,height:h,data:new Uint8ClampedArray(data)},profile,{mode:'color'});
  await png(preview.data,'corrected.png');
  const palette=P.profilePalette(profile);
  const mixed=[[34,134,150],[210,95,15],[234,177,124],[238,209,169],[128,128,128],[220,220,220]];
  const names=['CYAN','ORANGE','SKIN','CREAM','GRAY 128','GRAY 220'];
  let svg='<svg xmlns="http://www.w3.org/2000/svg" width="800" height="480"><rect width="800" height="480" fill="white"/><g font-family="monospace" font-size="14" fill="black">';
  svg+='<text x="16" y="29" font-size="20">EL073TF1 / COLOR CHECK 01</text><text x="16" y="51">Native inks</text>';
  const block=(rgb,i,y,label)=>{
    const x=16+i*128;
    svg+=`<rect x="${x}" y="${y}" width="120" height="86" fill="rgb(${rgb})" stroke="black"/><text x="${x}" y="${y+105}">${label}</text>`;
  };
  palette.forEach((rgb,i)=>block(rgb,i,64,inks[i].toUpperCase()));
  svg+='<text x="16" y="202">Mixed colors (reference RGB, not measured reflectance)</text>';
  mixed.forEach((rgb,i)=>block(rgb,i,216,names[i]));
  for(let i=0;i<16;i++){
    const v=i*17;svg+=`<rect x="${16+i*48}" y="352" width="48" height="60" fill="rgb(${v},${v},${v})"/><text x="${18+i*48}" y="433">${v}</text>`;
  }
  svg+='<text x="16" y="460">800x480 / six inks / full refresh</text></g><rect x="3" y="3" width="794" height="474" fill="none" stroke="black"/></svg>';
  const chart=await sharp(Buffer.from(svg)).ensureAlpha().raw().toBuffer();
  // Keep labels binary; grayscale test data belongs inside the swatches.
  for(let y=0;y<h;y++)if(y<60||(y>150&&y<216)||(y>302&&y<352)||y>412)
    for(let x=0;x<w;x++){
      const p=(y*w+x)*4;
      if(Math.max(chart[p],chart[p+1],chart[p+2])-Math.min(chart[p],chart[p+1],chart[p+2])<=8)
        chart[p]=chart[p+1]=chart[p+2]=chart[p]<160?0:255;
    }
  const native=P.processProfile({width:w,height:h,data:new Uint8ClampedArray(chart)},profile,{mode:'color'});
  await png(native.data,'calibration.png');
  const ramps=[[[255,232,0],[20,75,45]],[[255,255,255],[20,80,185]],
    [[230,110,95],[30,5,12]],[[238,209,169],[20,65,110]],
    [[255,232,0],[70,58,0]],[[245,145,35],[100,10,8]]];
  let card='<svg xmlns="http://www.w3.org/2000/svg" width="800" height="480"><rect width="800" height="480" fill="white"/>';
  card+='<g font-family="sans-serif" font-size="18" font-weight="700"><text x="16" y="28">EL073TF1 / 48 MIXED-COLOR PATCHES</text>';
  ramps.forEach(([a,b],row)=>{
    for(let col=0;col<8;col++){
      const t=col/7,rgb=a.map((v,k)=>Math.round(v+(b[k]-v)*t)),x=16+col*96,y=44+row*64;
      card+=`<rect x="${x}" y="${y}" width="96" height="64" fill="rgb(${rgb})"/>`;
      const ink=.2126*rgb[0]+.7152*rgb[1]+.0722*rgb[2]>140?'black':'white';
      card+=`<text x="${x+7}" y="${y+21}" fill="${ink}">${String(row*8+col).padStart(2,'0')}</text>`;
    }
  });
  card+='<text x="16" y="456" font-size="14" font-weight="400">6 native inks / spatial dithering / not 48 native pixel states</text></g></svg>';
  const raw48=await sharp(Buffer.from(card)).ensureAlpha().raw().toBuffer();
  const colors48=P.processProfile({width:w,height:h,data:new Uint8ClampedArray(raw48)},profile,{mode:'color'});
  await png(colors48.data,'calibration-48.png');
  console.log(JSON.stringify({output:out,files:['source.png','corrected.png','calibration.png','calibration-48.png'],physicalCalibration:false}));
})().catch(e=>{console.error(e.message);process.exitCode=1;});
