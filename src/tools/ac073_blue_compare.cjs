// Local chart analysis only; private PNGs stay out of the repository.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const sharp=require('sharp');
const P=require('../web/image_processor.js');require('../web/opendisplay_dither.js');
const input=process.argv[2],option=process.argv.find(v=>v.startsWith('--blue='));
const oldFile=process.argv[3]?.startsWith('--')?null:process.argv[3],blueBoost=option?Number(option.slice(7)):0;
if(!input||!Number.isFinite(blueBoost)||blueBoost<0||blueBoost>100)throw Error('Usage: node tools/ac073_blue_compare.cjs INPUT [OLD_ENCODED_PNG] [--blue=0..100]');
const width=800,height=480;
const profile={id:55,width,height,family:'e7',profileId:'ac073tc1-7c-v1',inks:['black','white','red','yellow','blue','green','orange']};
const params={el073Algorithm:'ac073-spec-fs',blueBoost},palette=P.profilePalette(profile);
async function read(file){
  const meta=await sharp(file).metadata();assert(meta.width===width&&meta.height===height,'Expected 800x480 RGB chart');
  return sharp(file).flatten({background:'#fff'}).ensureAlpha().raw().toBuffer();
}
function patches(data,source){
  return Array.from({length:12},(_,i)=>{
    const x=55+i%4*195,y=100+Math.floor(i/4)*96,w=100,h=28,counts=palette.map(()=>0);
    for(let yy=y;yy<y+h;yy++)for(let xx=x;xx<x+w;xx++){
      const q=(yy*width+xx)*4,k=palette.findIndex(rgb=>rgb.every((v,c)=>data[q+c]===v));
      assert(k>=0,'Non-native output ink');counts[k]++;
    }
    const q=((y+10)*width+x+10)*4;
    return {patch:i+1,source:[...source.subarray(q,q+3)],
      coverage:Object.fromEntries(counts.map((n,k)=>[profile.inks[k],Number((100*n/(w*h)).toFixed(3))]))};
  });
}
(async()=>{
  const source=await read(input),im=P.processProfile({width,height,data:new Uint8ClampedArray(source)},profile,params);
  const rows=patches(im.data,source),report={algorithm:P.algorithmRevision(profile,params),blueBoost,
    reference:'Nominal Lab, assumed D65; software counts, not physical color calibration',rows};
  if(oldFile)report.before=patches(await read(oldFile),source);
  let native=0;
  for(let q=0;q<source.length;q+=4)if(palette.some(rgb=>rgb.every((v,c)=>source[q+c]===v))){
    assert.deepEqual([...im.data.subarray(q,q+4)],[...source.subarray(q,q+4)],'Native anchor changed');native++;
  }
  report.nativePixelsPreserved=native;
  assert.deepEqual(rows[0].source,[240,248,255],'Input does not match the supplied chart layout');
  assert(rows[0].coverage.blue>0&&rows[0].coverage.black===0);
  assert(rows[11].coverage.black>5&&rows[11].coverage.blue>50);
  assert.equal(rows[10].coverage.blue,100);
  const directory=path.resolve(blueBoost?'output/ac073-blue-boost/chart-'+blueBoost:'output/ac073-blue');fs.mkdirSync(directory,{recursive:true});
  const appearance=P.appearancePreview(im,profile,params);
  await sharp(Buffer.from(im.data),{raw:{width,height,channels:4}}).png().toFile(path.join(directory,'relative-v2-encoded.png'));
  await sharp(Buffer.from(appearance.data),{raw:{width,height,channels:4}}).png().toFile(path.join(directory,'relative-v2-reference.png'));
  fs.writeFileSync(path.join(directory,'metrics.json'),JSON.stringify(report,null,2)+'\n');
  console.log(JSON.stringify(report,null,2));
})().catch(error=>{console.error(error);process.exitCode=1;});
