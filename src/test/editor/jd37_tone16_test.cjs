const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const P=require('../../web/image_processor.js');

const status={panel:37,panel_width:400,panel_height:300,image_profile:{
  id:'jd79668-v1',color_type:'bwry',inks:['black','white','red','yellow'],jd37_tone16:true}};
const profile=P.profileFromStatus(status);
const palette=P.jd37Tone16Palette();
const paletteKeys=palette.map(rgb=>rgb.join(','));
assert(profile.jd37Tone16);
assert.equal(palette.length,64);
assert.equal(new Set(paletteKeys).size,64);
assert.equal(P.algorithmRevision(profile,{},'tone16'),'jd37-l04-tone16-v1');

// Canonical RGB belongs to the persisted file format shared by JS and C.
const inc=fs.readFileSync(path.join(__dirname,'../../main/jd37_photo_palette.inc'),'utf8');
const rows=Array.from(inc.matchAll(/\{\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*\}/g),m=>m.slice(1,4).map(Number));
assert.deepEqual(rows,palette);

function flat(rgb){const data=new Uint8ClampedArray(400*300*4);for(let i=0;i<data.length;i+=4)data.set(rgb,i);return {width:400,height:300,data};}
function render(rgb,params={}){
  const im=P.processProfile(flat(rgb),profile,{mode:'tone16',...params});
  const ink=Array.from(im.data.slice(0,3));
  for(let i=0;i<im.data.length;i+=4){
    assert.equal(im.data[i],ink[0]);assert.equal(im.data[i+1],ink[1]);assert.equal(im.data[i+2],ink[2]);assert.equal(im.data[i+3],255);
  }
  return paletteKeys.indexOf(ink.join(','));
}
assert.equal(render([0,0,0,0]),0);
assert.equal(render([0,0,0,255]),16);
assert.equal(render([195,195,195,255]),3);
assert(render([195,195,195,255],{brightness:-64})>3);
const peach=render([225,180,150,255]);
assert(peach>16&&peach<32);
assert(render([225,180,150,255],{saturation:0})<=16);
assert(render([215,60,30,255])>=32);
assert(render([224,170,24,255])>=48);
const missing=P.profileFromStatus({...status,image_profile:{...status.image_profile,jd37_tone16:false}});
assert(!missing.jd37Tone16);
assert.throws(()=>P.processProfile(flat([0,0,0,255]),missing,{mode:'tone16'}));
assert.throws(()=>P.markPhotoPng(new Blob(),missing,'tone16'));
assert(!P.profileFromStatus({...status,panel_width:300}).jd37Tone16);
assert(!P.profileFromStatus({...status,image_profile:{...status.image_profile,jd37_tone16:'true'}}).jd37Tone16);
// Paired native tones should smooth a ramp without adding red/yellow specks
// to gray or introducing the old pink stripe in a saturated red/yellow sweep.
const saved=P.profileDefaults(profile,'tone16');
assert.equal(saved.dotPattern,'soft');
const defaults={...saved,dotPattern:'adaptive16'};
assert.equal(defaults.dither,80);
assert.equal(P.algorithmRevision(profile,defaults,'tone16'),'jd37-l04-tone16-adaptive-v1');
assert.equal(P.profileTuning(profile,{dotPattern:'adaptive16'},'color').dotPattern,'soft');
assert.equal(P.profileTuning(missing,defaults,'tone16').dotPattern,'soft');
const input=flat([0,0,0,0]);
for(let y=0;y<300;y++)for(let x=0;x<400;x++){
  const t=x/399,g=Math.round(255*t);
  const rgb=y<128?[g,g,g]:y<192?[172+79*t,36+160*t,22+41*t]:
    y<224?[0,0,0]:y<256?[255,255,255]:y<288?[195,195,195]:[255,0,0,0];
  input.data.set(rgb.length===4?rgb:[...rgb,255],(y*400+x)*4);
}
const codes=palette.map(([r,g,b])=>(r<<16)|(g<<8)|b);
const code=(d,i)=>codes.indexOf((d[i]<<16)|(d[i+1]<<8)|d[i+2]);
const convert=params=>P.processProfile({...input,data:input.data.slice()},profile,{mode:'tone16',...params}).data;
const base=convert({}), mixed=convert(defaults);
assert.deepEqual(convert({...defaults,dither:0}),base);
const portrait={...defaults,dotPattern:'portrait16'};
assert.equal(P.algorithmRevision(profile,portrait,'tone16'),'jd37-l04-tone16-portrait-v3');
assert.deepEqual(convert({...portrait,dither:0}),base);
const faces=convert(portrait),gray=convert({...portrait,saturation:0});
assert.deepEqual(convert(portrait),faces);
assert.notDeepEqual(mixed,faces);
for(let p=0;p<gray.length;p+=4){
  assert(code(gray,p)>=0&&code(gray,p)<=16);
  assert(code(faces,p)>=0&&faces[p+3]===255);
  if(p>=288*400*4)assert.equal(code(faces,p),0);
}
assert.deepEqual(convert({dotPattern:'soft',dither:100}),base);
assert.deepEqual(convert(defaults),mixed,'the same source must always produce the same pattern');
assert.notDeepEqual(mixed,convert({...defaults,dither:160}));
assert.throws(()=>P.processProfile(input,missing,{...defaults,mode:'tone16'}));
const luma=(d,i)=>.299*d[i]+.587*d[i+1]+.114*d[i+2];
let baseError=0,mixedError=0,blended=0;
for(let x=0;x<400;x++){
  const seen=new Set();
  let before=0,after=0;
  for(let y=0;y<300;y++){
    const i=(y*400+x)*4,k=code(mixed,i);
    assert.equal(mixed[i+3],255);
    assert(k>=0);
    if(y<128){
      assert(k<=16);
      if(y<64){seen.add(k);before+=luma(base,i);after+=luma(mixed,i);}
    }else if(y<192)assert(k>=32,'saturated ramp should stay on warm inks');
    else if(y<224)assert.equal(k,16);
    else if(y<256||y>=288)assert.equal(k,0);
  }
  const ladder=[0,1,2,3,4,5,6,7,8,9,11,13,15,16];
  if(seen.size>1){
    const [a,b]=[...seen];assert.equal(seen.size,2);
    assert.equal(Math.abs(ladder.indexOf(a)-ladder.indexOf(b)),1);
    blended++;
  }
  const target=32+200*input.data[x*4]/255;
  baseError+=Math.abs(before/64-target);
  mixedError+=Math.abs(after/64-target);
}
assert(blended>120 && mixedError<baseError*.85,'gray ramp must gain intermediate shades');
console.log('ID37 ramp:',blended,'blended columns, mean luma error',baseError/400,'->',mixedError/400);

// Use an inner neutral ramp: the native intervals are not equally spaced.
// Measure a column mean rather than rewarding a flat, posterized result.
const ramp=flat([0,0,0,255]);
for(let i=0;i<400*300;i++){
  const g=Math.round(68+124*(i%400)/399);
  ramp.data.fill(g,i*4,i*4+3);
}
function banding(params){
  const out=P.processProfile({...ramp,data:ramp.data.slice()},profile,params).data;
  let uniform=0,maxStep=0;
  const means=[];
  for(let x=5;x<395;x++){
    let sum=0;const used=new Set();
    for(let y=0;y<300;y++){
      const i=(400*y+x)*4,k=code(out,i);
      assert(k>=0&&k<=16,'no chromatic ink in gray ramp');
      used.add(k);sum+=luma(out,i);
    }
    if(used.size===1)uniform++;
    means.push(sum/300);
    if(means.length>4)maxStep=Math.max(maxStep,Math.abs(means.at(-1)-means.at(-5)));
  }
  return {uniform,maxStep};
}
const solidRamp=banding({mode:'tone16',dotPattern:'soft'});
const smoothRamp=banding({mode:'tone16',dotPattern:'portrait16',dither:80,grainSuppression:100});
assert(smoothRamp.maxStep<solidRamp.maxStep*.35&&smoothRamp.uniform<20);
console.log('JD37 gray ramp max 4px step:',solidRamp.maxStep,'->',smoothRamp.maxStep);
// Flat, muted warm wall beside a sharp dark feature: suppress color dots
// without diffusing the bright side across the contour.
const wall=flat([140,110,77,255]);
for(let y=0;y<300;y++)for(let x=198;x<202;x++)wall.data.fill(0,(y*400+x)*4,(y*400+x)*4+3);
function pigmentCount(grainSuppression){
  const out=P.processProfile({...wall,data:wall.data.slice()},profile,{mode:'tone16',dotPattern:'portrait16',dither:80,grainSuppression}).data;
  let colored=0;
  for(let i=0;i<400*300;i++){
    const x=i%400,k=code(out,4*i);
    if(x<185&&k>16)colored++;
    if(x===200)assert.equal(k,16);
  }
  return colored;
}
assert(pigmentCount(100)<pigmentCount(0)*.1);

const clean={mode:'tone16',dotPattern:'portrait16',cleanBackdrop:true,dither:80};
assert.equal(P.algorithmRevision(profile,clean,'tone16'),'jd37-l04-tone16-clean-v1');
assert.equal(P.profileTuning(missing,clean,'tone16').cleanBackdrop,undefined);
assert.equal(P.profileTuning(profile,{...clean,dither:0},'tone16').cleanBackdrop,undefined);
const solidBackground=()=>flat([145,115,82,255]);
const plain=solidBackground(),protectedFrame=solidBackground();
assert.deepEqual(P.processProfile(plain,profile,clean).data,
  P.processProfile(protectedFrame,profile,{...clean,cleanBackdrop:false}).data,
  'do not flatten a completely uniform image');
assert.deepEqual(convert({...clean,dither:0}),base);
(async()=>{
  const bytes=new Uint8Array(await P.markPhotoPng(new Blob([new Uint8Array(37)]),profile,'tone16').arrayBuffer());
  assert.deepEqual(Array.from(bytes.slice(33,47)),[0,0,0,2,109,115,80,71,3,1,0x59,0x28,0xd0,0x8a]);
  console.log('ID37 native 16-tone: calibrated palette, solid tones, tuning, geometry and PNG marker passed');
})().catch(error=>{console.error(error);process.exitCode=1;});
