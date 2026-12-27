const assert=require('node:assert/strict');
const P=require('../../web/image_processor.js');
const inks=['black','white','red','yellow','blue','green'];
const profile=(id,w,h)=>({id,width:w,height:h,family:'e6',profileId:id===54?'e6-el073tf1-v1':'e6-gdeh037e01-v1',inks});
function patch(rgb,id=54,params={}){
  const width=128,height=128,data=new Uint8ClampedArray(width*height*4);
  for(let i=0;i<data.length;i+=4)data.set([...rgb,255],i);
  return P.processProfile({width,height,data},profile(id,width,height),{mode:'color',...params});
}
function stats(im){
  const sum=[0,0,0],counts=new Map(),palette=P.profilePalette(profile(54,im.width,im.height));
  for(let i=0;i<im.data.length;i+=4){
    const rgb=Array.from(im.data.subarray(i,i+3)),key=rgb.join(',');
    assert(palette.some(c=>c.every((v,k)=>v===rgb[k])));assert.equal(im.data[i+3],255);
    counts.set(key,(counts.get(key)||0)+1);rgb.forEach((v,k)=>sum[k]+=v);
  }
  return {mean:sum.map(v=>v/(im.width*im.height)),counts};
}
let passed=0;const test=(name,fn)=>{fn();passed++;console.log('PASS '+name);};
for(const rgb of [[34,134,150],[210,95,15],[238,209,169],[234,177,124]]){
  test('ID54 reference-RGB mixture improves '+rgb,()=>{
    const before=stats(patch(rgb,49)),after=stats(patch(rgb));
    const error=s=>Math.hypot(...s.mean.map((v,i)=>v-rgb[i]));
    assert(error(after)<error(before)*.4);assert(after.counts.size>1);
    if(rgb[0]===34){assert(after.counts.has('20,80,185'));assert(after.counts.has('40,150,90'));}
    if(rgb[0]===210){assert(after.counts.has('196,36,28'));assert(after.counts.has('255,232,0'));}
  });
}
test('native six-ink patches stay exact',()=>{
  for(const rgb of P.profilePalette(profile(54,128,128))){
    const s=stats(patch(rgb));assert.equal(s.counts.size,1);assert(s.counts.has(rgb.join(',')));
  }
});
test('gray ramp is BW only, monotonic, without clipped shadows or highlights',()=>{
  let last=-1;
  for(const value of [0,16,32,64,128,192,220,240,255]){
    const s=stats(patch([value,value,value]));
    for(const k of s.counts.keys())assert(['0,0,0','255,255,255'].includes(k));
    assert(Math.abs(s.mean[0]-value)<2);assert(s.mean[0]>last);last=s.mean[0];
  }
});
test('output is deterministic and responds to tuning/dither',()=>{
  assert.deepEqual(patch([34,134,150]).data,patch([34,134,150]).data);
  assert.equal(stats(patch([34,134,150],54,{dither:0})).counts.size,1);
  assert.notDeepEqual(patch([234,177,124]).data,patch([234,177,124],54,{brightness:12,gamma:110,contrast:105}).data);
});
test('ID54 saturation is opt-in, reversible and restricted to color mode',()=>{
  const rgb=[210,95,15];
  assert.equal(P.profileDefaults(profile(54,128,128),'color').saturation,100);
  assert.deepEqual(patch(rgb).data,patch(rgb,54,{saturation:100}).data);
  assert.notDeepEqual(patch(rgb).data,patch(rgb,54,{saturation:130}).data);
  const gray=stats(patch(rgb,54,{saturation:0}));
  for(const k of gray.counts.keys())assert(['0,0,0','255,255,255'].includes(k));
  for(const mode of ['mono','text'])assert.deepEqual(patch(rgb,54,{mode,saturation:100}).data,patch(rgb,54,{mode,saturation:160}).data);
  assert.deepEqual(patch(rgb,49,{saturation:100}).data,patch(rgb,49,{saturation:160}).data);
});
test('saturation enhancement preserves native inks, grayscale and legal output',()=>{
  for(const rgb of [...P.profilePalette(profile(54,128,128)),[128,128,128],[220,220,220]])
    assert.deepEqual(patch(rgb).data,patch(rgb,54,{saturation:160}).data);
  for(const rgb of [[34,134,150],[210,95,15],[234,177,124],[238,209,169]])stats(patch(rgb,54,{saturation:160}));
});
function parityInput(){
  const width=64,height=48,data=new Uint8ClampedArray(width*height*4),palette=P.profilePalette(profile(54,width,height));
  for(let y=0;y<height;y++)for(let x=0;x<width;x++){
    const rgb=y<8?Array(3).fill(Math.floor(x*255/63)):y<16?palette[x%6]:[(x*17+y*11)%256,(x*7+y*23)%256,(x*31+y*3)%256];
    data.set([...rgb,255],(y*width+x)*4);
  }
  return {width,height,data};
}
test('fixed-point wire-plane fingerprint agrees with the C fixture',()=>{
  const im=P.processProfile(parityInput(),profile(54,64,48),{mode:'color'}),palette=P.profilePalette(profile(54,64,48));
  const planes=Array.from({length:5},(_,i)=>new Uint8Array(64*48/8).fill(i?0:255));
  for(let y=0;y<48;y++)for(let x=0;x<64;x++){
    const pos=(y*64+x)*4,k=palette.findIndex(c=>c.every((v,i)=>v===im.data[pos+i])),off=y*8+(x>>3),bit=128>>(x&7);
    assert(k>=0);if(k===0)planes[0][off]&=~bit;else if(k>1)planes[k-1][off]|=bit;
  }
  let hash=14695981039346656037n;
  for(const p of planes)for(const v of p)hash=BigInt.asUintN(64,(hash^BigInt(v))*1099511628211n);
  console.log('EL073TF1 parity fingerprint: 0x'+hash.toString(16));
  assert.equal(hash.toString(16),'c79595740ed826a4');
});
test('EL073 algorithm settings migrate conservatively and stay panel scoped',()=>{
  const p=profile(54,64,48);
  assert.equal(P.profileTuning(p,{},'color').el073Algorithm,'q4');
  assert.equal(P.profileTuning(p,{el073Algorithm:'unknown'},'color').el073Algorithm,'q4');
  assert.equal(P.profileTuning(profile(49,64,48),{el073Algorithm:'opendisplay-dbs'},'color').el073Algorithm,undefined);
  assert.equal(P.needsDitherWorker(p,{el073Algorithm:'opendisplay-dbs'},'mono'),false);
});
test('a missing OpenDisplay engine fails rather than using a different algorithm',()=>{
  assert.throws(()=>patch([34,134,150],54,{el073Algorithm:'opendisplay-fs'}),/module unavailable/);
});
require('../../web/opendisplay_dither.js');
const algorithms=['q4','opendisplay-fs','opendisplay-burkes','opendisplay-dbs'];
test('all selectable algorithms produce different, repeatable native six-color frames',()=>{
  const hashes=[];
  for(const el073Algorithm of algorithms){
    const a=P.processProfile(parityInput(),profile(54,64,48),{el073Algorithm});
    const b=P.processProfile(parityInput(),profile(54,64,48),{el073Algorithm});
    assert.deepEqual(a.data,b.data);stats(a);
    hashes.push(require('node:crypto').createHash('sha256').update(a.data).digest('hex'));
  }
  assert.equal(new Set(hashes).size,algorithms.length);
});
test('processed PNG colors and transparent white survive each OpenDisplay option',()=>{
  for(const el073Algorithm of algorithms.slice(1)){
    for(const rgb of P.profilePalette(profile(54,128,128))){
      const s=stats(patch(rgb,54,{el073Algorithm}));assert.equal(s.counts.size,1);assert(s.counts.has(rgb.join(',')));
    }
    const im=parityInput();im.data.fill(0);
    const s=stats(P.processProfile(im,profile(54,64,48),{el073Algorithm}));
    assert.equal(s.counts.size,1);assert(s.counts.has('255,255,255'));
  }
});
test('presets preserve algorithm, remain reversible and label manual edits custom',()=>{
  const p=profile(54,64,48),hashes=[];
  for(const name of ['natural','vivid','soft','detail']){
    const params=P.el073Preset(p,name,'opendisplay-burkes');
    assert.equal(params.el073Algorithm,'opendisplay-burkes');
    assert.equal(P.el073PresetName(p,params),name);
    const im=P.processProfile(parityInput(),p,params);stats(im);
    hashes.push(require('node:crypto').createHash('sha256').update(im.data).digest('hex'));
    assert.equal(P.el073PresetName(p,{...params,brightness:7}),'custom');
  }
  assert.equal(new Set(hashes).size,4);
  assert.deepEqual(P.el073Preset(p,'natural'),P.profileDefaults(p,'color'));
  assert.throws(()=>P.el073Preset(p,'__proto__'),/Invalid/);
});
test('OpenDisplay choices do not change other six-color panels',()=>{
  assert.deepEqual(patch([34,134,150],49).data,patch([34,134,150],49,{el073Algorithm:'opendisplay-dbs'}).data);
});
console.log(`${passed} EL073TF1 color tests passed`);
