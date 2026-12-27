export const NAMES=['black','white','red','yellow','blue','green'];
export const NATIVE={black:[0,0,0],white:[255,255,255],red:[196,36,28],yellow:[255,232,0],blue:[20,80,185],green:[40,150,90]};
const rgbKey=(r,g,b)=>(r<<16)|(g<<8)|b;
const NATIVE_LOOKUP=new Map(NAMES.map((n,i)=>[rgbKey(...NATIVE[n]),i]));
// OpenDisplay 6.1.1 SPECTRA_7_3_6COLOR_V2, a reference, NOT this user's calibration.
export const REFERENCE={black:[31,24,41],white:[168,180,182],red:[113,24,19],yellow:[180,173,0],blue:[36,70,139],green:[50,84,60]};
export const PROFILES=[
  {id:'baseline-natural',engine:'baseline',group:'baseline',label:'当前自然',palette:'canonical',options:{mode:'color',saturation:100}},
  {id:'baseline-vivid',engine:'baseline',group:'baseline',label:'当前鲜艳原型',palette:'canonical',options:{mode:'color',saturation:130}},
  {id:'opendisplay-control',engine:'opendisplay',group:'control',label:'OpenDisplay 同色板',palette:'canonical',options:{mode:3,serpentine:true,tone:'off',gamut:'off'}},
  {id:'epdoptimize-control',engine:'epdoptimize',group:'control',label:'epdoptimize 同色板',palette:'canonical',options:{ditheringType:'errorDiffusion',errorDiffusionMatrix:'floydSteinberg',colorMatching:'lab',serpentine:true,processingEngine:'js',toneMapping:{mode:'off'},dynamicRangeCompression:false}},
  {id:'opendisplay-natural',engine:'opendisplay',group:'pipeline',label:'OpenDisplay 自然候选',palette:'reference',options:{mode:1,serpentine:true,tone:'auto',gamut:'auto',saturation:1}},
  {id:'opendisplay-vivid',engine:'opendisplay',group:'pipeline',label:'OpenDisplay 鲜艳候选',palette:'reference',options:{mode:1,serpentine:true,tone:'auto',gamut:'auto',saturation:1.25}},
  {id:'opendisplay-direct',engine:'opendisplay',group:'candidate',label:'OpenDisplay 保色增艳',palette:'canonical',options:{mode:1,serpentine:true,tone:'off',gamut:'off',saturation:1.15}},
  {id:'opendisplay-dbs',engine:'opendisplay',group:'experimental',label:'OpenDisplay 保色 DBS',palette:'canonical',options:{mode:1,serpentine:true,tone:'off',gamut:'off',saturation:1.15,dbs:{maxPasses:2,viewingDistanceCm:40,ppi:127}}},
  {id:'epdoptimize-natural',engine:'epdoptimize',group:'pipeline',label:'epdoptimize 自然候选',palette:'reference',options:{ditheringType:'errorDiffusion',errorDiffusionMatrix:'burkes',colorMatching:'lab',serpentine:true,processingEngine:'js',dynamicRangeCompression:{mode:'auto',strength:1,preserveWhite:true},toneMapping:{exposure:0,saturation:0,contrast:0}}},
  {id:'epdoptimize-vivid',engine:'epdoptimize',group:'pipeline',label:'epdoptimize 鲜艳候选',palette:'reference',options:{ditheringType:'errorDiffusion',errorDiffusionMatrix:'burkes',colorMatching:'lab',serpentine:true,processingEngine:'js',dynamicRangeCompression:{mode:'auto',strength:1,preserveWhite:true},toneMapping:{exposure:0,saturation:.25,contrast:.05}}}
];
export function validateImage(image){
  if(!image||!Number.isInteger(image.width)||!Number.isInteger(image.height)||image.width<1||image.height<1||image.width*image.height>384000||!(image.data instanceof Uint8ClampedArray)||image.data.length!==image.width*image.height*4)throw Error('Invalid image contract');
  for(let i=3;i<image.data.length;i+=4)if(image.data[i]!==255)throw Error('Composite on white before comparison');
}
export function nativeIndices(image){
  const out=new Uint8Array(image.width*image.height),data=image.data;
  for(let i=0;i<out.length;i++){
    const p=i*4,k=NATIVE_LOOKUP.get(rgbKey(data[p],data[p+1],data[p+2]));
    if(k===undefined)return null;out[i]=k;
  }
  return out;
}
export function renderIndices(indices,palette=NATIVE){
  const out=new Uint8ClampedArray(indices.length*4);
  for(let i=0;i<indices.length;i++){
    if(indices[i]>=NAMES.length)throw Error('Illegal ink index');
    const p=i*4,c=palette[NAMES[indices[i]]];out[p]=c[0];out[p+1]=c[1];out[p+2]=c[2];out[p+3]=255;
  }
  return out;
}
export function memoryCanvas(image){
  let data={width:image.width,height:image.height,data:image.data.slice()};
  const ctx={getImageData(x,y,w,h){if(x||y||w!==data.width||h!==data.height)throw Error('Unsupported canvas read');return {...data,data:data.data.slice()};},putImageData(im,x,y){if(x||y)throw Error('Unsupported canvas write');data={...im,data:im.data.slice()};}};
  return {width:image.width,height:image.height,getContext:type=>type==='2d'?ctx:null};
}
export async function processCandidate(image,id,libraries,{canvasFactory=memoryCanvas,raw=false}={}){
  validateImage(image);
  const config=PROFILES.find(c=>c.id===id);if(!config)throw Error('Unknown candidate');
  const passthrough=raw?null:nativeIndices(image);
  if(passthrough)return {indices:passthrough,passthrough:true};
  const work={...image,data:image.data.slice()},palette=config.palette==='reference'?REFERENCE:NATIVE;
  let indices;
  if(config.engine==='baseline'){
    const profile={id:54,width:image.width,height:image.height,family:'e6',profileId:'e6-el073tf1-v1',inks:NAMES};
    const result=libraries.baseline.processProfile(work,profile,config.options);
    indices=nativeIndices(result);if(!indices)throw Error('Baseline emitted unsupported RGB');
  }else if(config.engine==='opendisplay'){
    // Omit OpenDisplay's wire scheme: this adapter passes semantic colors, never its protocol enum to MSP.
    const p={colors:Object.fromEntries(NAMES.map(n=>[n,{r:palette[n][0],g:palette[n][1],b:palette[n][2]}])),accent:'red'};
    const result=libraries.opendisplay.ditherImage(work,p,config.options);
    if(result.width!==image.width||result.height!==image.height||result.indices.length!==image.width*image.height)throw Error('OpenDisplay result geometry');
    const names=Object.keys(p.colors);
    result.palette.forEach((rgb,i)=>{if(!names[i]||[rgb.r,rgb.g,rgb.b].join(',')!==palette[names[i]].join(','))throw Error('OpenDisplay palette order changed');});
    indices=Uint8Array.from(result.indices,i=>{if(i>=names.length)throw Error('Invalid OpenDisplay ink');return NAMES.indexOf(names[i]);});
  }else{
    const hex=rgb=>'#'+rgb.map(c=>c.toString(16).padStart(2,'0')).join('');
    const p=NAMES.map(name=>({name,color:hex(palette[name]),deviceColor:hex(NATIVE[name])}));
    const input=canvasFactory(work),output=canvasFactory(work);
    await libraries.epdoptimize.ditherImage(input,output,{...config.options,palette:p});
    const result=output.getContext('2d').getImageData(0,0,image.width,image.height);
    const lookup=new Map(NAMES.map((name,i)=>[rgbKey(...palette[name]),i]));
    indices=new Uint8Array(image.width*image.height);
    for(let i=0;i<indices.length;i++){
      const p=i*4,k=lookup.get(rgbKey(result.data[p],result.data[p+1],result.data[p+2]));
      if(k===undefined||result.data[i*4+3]!==255)throw Error('epdoptimize emitted an unexpected color');indices[i]=k;
    }
  }
  renderIndices(indices);
  return {indices,passthrough:false};
}
