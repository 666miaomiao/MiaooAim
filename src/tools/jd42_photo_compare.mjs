// Reproducible, offline ID37 generated-photo acceptance report. No device/API use.
import fs from 'node:fs/promises';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {createRequire} from 'node:module';
import {createHash} from 'node:crypto';
import processor from '../web/image_processor.js';

const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
const require=createRequire(import.meta.url);
const sharp=require('sharp');
const {run,profile,solid}=require(path.join(root,'test/editor/jd42_photo_test.cjs'));
const GENERATED_PHOTO_PRESET=processor.generatedPhotoPreset(profile);
const indexed = image => sharp(Buffer.from(image.data),{raw:{width:image.width,height:image.height,channels:4}})
  .png({palette:true,colors:4,compressionLevel:9,dither:0}).toBuffer();
const photoSource='../docs/images/device-42-cat.jpg';
const argument=process.argv.indexOf('--out');
const output=path.resolve(root,argument>=0?process.argv[argument+1]:'output/jd42-photo-v2-20261030');
if(!output.startsWith(path.join(root,'output')+path.sep))throw Error('Output must be inside workspace output/');
await fs.mkdir(output,{recursive:true});
const digest=bytes=>createHash('sha256').update(bytes).digest('hex');
const encode=async image=>sharp(Buffer.from(image.data),{raw:{width:image.width,height:image.height,channels:4}}).png().toBuffer();

function toneChart(){
  const image=solid([255,255,255]);
  const gray=[0,16,24,32,48,64,96,128,160,192,224,255];
  for(let y=0;y<300;y++)for(let x=0;x<400;x++){
    const row=Math.floor(y/50),v=gray[Math.min(11,Math.floor(x*12/400))];
    const color=row===0?[v,v,v]:row===1?[Math.min(255,v+8),v,Math.max(0,v-8)]:
      row===2?[v,Math.round(v*.64),Math.round(v*.48)]:row===3?[Math.round(v*.35),v,Math.round(v*.53)]:
      row===4?[Math.round(v*.38),Math.round(v*.65),v]:[v,Math.round(v*.9),Math.round(v*.4)];
    image.data.set([...color,255],(y*400+x)*4);
  }
  return image;
}
function detailChart(){
  const image=solid([255,255,255]);
  for(let y=0;y<300;y++)for(let x=0;x<400;x++){
    let color=[Math.round(x*255/399),Math.round(x*255/399),Math.round(x*255/399)];
    if(y<100)color=[Math.round(x*80/399),Math.round(x*80/399),Math.round(x*80/399)];
    if(y>=200)color=[255,255,255];
    if(y>=210&&y<282&&x>=20&&x<92)color=(((x-20)>>2)^((y-210)>>2))&1?[0,0,0]:[255,255,255];
    if(y>=215&&y<280&&x>=130&&x<380&&((x-130)%12<2||(y-215)%16<2))color=[0,0,0];
    if(x===0||y===0||x===399||y===299)color=[0,0,0];
    image.data.set([...color,255],(y*400+x)*4);
  }
  return image;
}
const inputs=[
  {name:'tone-chart',label:'Continuous tone / low-chroma chart',bytes:await encode(toneChart()),source:'generated diagnostic fixture'},
  {name:'fine-detail',label:'Shadow ramps / binary fine detail',bytes:await encode(detailChart()),source:'generated diagnostic fixture'},
  {name:'cat',label:'Device photograph',bytes:await fs.readFile(path.join(root,photoSource)),source:photoSource},
];
const rows=[];const overlays=[];const cellW=400,gap=18,header=64,rowH=335;
for(let index=0;index<inputs.length;index++){
  const input=inputs[index];
  const source=await sharp(input.bytes).rotate().toColourspace('srgb').resize(400,300,{fit:'contain',background:'#ffffff',kernel:sharp.kernel.lanczos3}).flatten({background:'#ffffff'}).png().toBuffer();
  const normalized=await sharp(source).ensureAlpha().raw().toBuffer();
  const frame=()=>({width:400,height:300,data:new Uint8ClampedArray(normalized)});
  const old=await indexed(processor.processProfile(frame(),profile));
  const expected=processor.processGeneratedPhoto(frame(),profile);
  const next=await indexed(expected);
  const meta=await sharp(next).metadata();
  if(!meta.isPalette || next.length>1024*1024)throw Error('Invalid indexed PNG: '+input.name);
  const decoded=await sharp(next).ensureAlpha().raw().toBuffer();
  if(!decoded.equals(Buffer.from(expected.data)))throw Error('PNG introduced pixel changes: '+input.name);
  for(const [suffix,bytes] of [['source',source],['old',old],['new',next]])await fs.writeFile(path.join(output,`${input.name}-${suffix}.png`),bytes);
  rows.push({name:input.name,source:input.source,source_sha256:digest(source),old_bytes:old.length,new_bytes:next.length,
    old_sha256:digest(old),new_sha256:digest(next),width:meta.width,height:meta.height,palette:meta.isPalette,png_matches_processor:true});
  for(const [column,bytes] of [source,old,next].entries())overlays.push({input:bytes,left:gap+column*(cellW+gap),top:header+index*rowH+24});
}
const width=3*cellW+4*gap,height=header+inputs.length*rowH+36;
const captions=`<svg width="${width}" height="${height}" xmlns="http://www.w3.org/2000/svg"><style>text{font-family:Arial,sans-serif;fill:#202020;font-size:16px}</style><text x="18" y="26">ID37 JD79668 generated-photo comparison - canonical ink RGB preview</text>${['Source (sRGB, same framing)','Generic Web conversion','jd42-photo-v2 candidate'].map((label,i)=>`<text x="${gap+i*(cellW+gap)}" y="52">${label}</text>`).join('')}${inputs.map((input,i)=>`<text x="18" y="${header+i*rowH+18}">${input.label}</text>`).join('')}<text x="18" y="${height-12}">Software preview only. Real panel color, lighting and visible texture still require device comparison.</text></svg>`;
await sharp({create:{width,height,channels:3,background:'#eeeeee'}}).composite([{input:Buffer.from(captions)},...overlays]).png().toFile(path.join(output,'comparison.png'));
const quality=run();
const report={preset:GENERATED_PHOTO_PRESET,hardware_profile:profile,parameters:processor.generatedPhotoTuning(profile),quality,
  images:rows,compression:{format:'indexed PNG',compressionLevel:9,encodingDither:0,limitBytes:1024*1024},
  real_hardware_verified:false,source_sha256:{processor:digest(await fs.readFile(path.join(root,'web/image_processor.js'))),generator:digest(await fs.readFile(fileURLToPath(import.meta.url))),photo:digest(await fs.readFile(path.join(root,photoSource)))}};
await fs.writeFile(path.join(output,'quality-report.json'),JSON.stringify(report,null,2)+'\n');
await fs.writeFile(path.join(output,'README.md'),`# ID37 generated-photo comparison\n\nPreset: \`${GENERATED_PHOTO_PRESET}\`; hardware contract remains \`jd79668-v1\`.\n\nInputs are generated continuous-tone/edge fixtures and the project README cat photograph. Both output variants use the device Web image processor.\n\nCompare \`comparison.png\` and each \`*-old.png\` / \`*-new.png\`. PNGs are 400x300 canonical four-ink data, not measured physical screen colors. Do not resize, screenshot or convert them to JPEG for physical comparison. \`quality-report.json\` records parameters, pixel checks and metric results.\n\nSoftware gates passed; physical appearance and readability are not yet verified. Use the same panel and lighting for full-refresh A/B, with the user performing display/flash operations.\n`);
console.log(JSON.stringify({output,images:rows.map(row=>({name:row.name,old_bytes:row.old_bytes,new_bytes:row.new_bytes})),periodicReduction:quality.periodicPower.reduction}));
