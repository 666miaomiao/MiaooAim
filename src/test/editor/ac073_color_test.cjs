const assert=require('node:assert/strict');
const P=require('../../web/image_processor.js');
require('../../web/opendisplay_dither.js');
const profile={id:55,width:64,height:48,family:'e7',profileId:'ac073tc1-7c-v1',inks:['black','white','red','yellow','blue','green','orange']};
const palette=P.profilePalette(profile),algorithms=['q4','opendisplay-fs','opendisplay-burkes','opendisplay-dbs','opendisplay-atkinson','ac073-spec-fs','ac073-spec-atkinson'];
const image=fn=>{
  const data=new Uint8ClampedArray(64*48*4);
  for(let y=0;y<48;y++)for(let x=0;x<64;x++)data.set([...fn(x,y),255],(y*64+x)*4);
  return {width:64,height:48,data};
};
const parity=()=>image((x,y)=>y<8?Array(3).fill(Math.floor(x*255/63)):y<16?palette[x%7]:[(x*17+y*11)%256,(x*7+y*23)%256,(x*31+y*3)%256]);
const run=(im,params={})=>P.processProfile(im,profile,{mode:'color',...params});
const colors=im=>{
  const seen=new Set();
  for(let i=0;i<im.data.length;i+=4){
    const rgb=[...im.data.subarray(i,i+3)];
    assert(palette.some(c=>c.every((v,k)=>v===rgb[k])));
    assert.equal(im.data[i+3],255);seen.add(rgb.join(','));
  }
  return seen;
};
const im=run(parity()),planes=Array.from({length:6},(_,i)=>new Uint8Array(384).fill(i?0:255));
for(let y=0;y<48;y++)for(let x=0;x<64;x++){
  const pos=(y*64+x)*4,k=palette.findIndex(c=>c.every((v,i)=>v===im.data[pos+i])),off=y*8+(x>>3),bit=128>>(x&7);
  assert(k>=0);if(k===0)planes[0][off]&=~bit;else if(k>1)planes[k-1][off]|=bit;
}
let hash=14695981039346656037n;
for(const p of planes)for(const v of p)hash=BigInt.asUintN(64,(hash^BigInt(v))*1099511628211n);
assert.equal(hash.toString(16),'962f7a48e27845ba','C/browser default pixel parity');
for(const el073Algorithm of algorithms){
  for(const ink of palette)assert.deepEqual([...colors(run(image(()=>ink),{el073Algorithm}))],[ink.join(',')]);
  for(const rgb of [[16,19,24],[130,137,141],[240,240,240]]){
    for(const color of colors(run(image(()=>rgb),{el073Algorithm})))assert(['0,0,0','255,255,255'].includes(color));
  }
  const mixed=colors(run(image(()=>[76,50,167]),{el073Algorithm}));
  assert(mixed.has('0,0,255'),'purple retains blue');
  if(el073Algorithm!=='ac073-spec-atkinson')assert(mixed.has('255,0,0'),'natural variants retain the weak red component of purple');
  const transparent=image(()=>[255,0,0]);for(let i=3;i<transparent.data.length;i+=4)transparent.data[i]=0;
  assert.deepEqual([...colors(run(transparent,{el073Algorithm}))],['255,255,255']);
}
const old=[[196,36,28],[255,232,0],[20,80,185],[40,150,90],[192,35,42],[242,197,35],[28,79,165],[34,120,65]];
for(let i=0;i<old.length;i++)assert.deepEqual([...colors(run(image(()=>old[i])))],[palette[i%4+2].join(',')]);
const hashes=algorithms.map(el073Algorithm=>require('node:crypto').createHash('sha256').update(run(parity(),{el073Algorithm}).data).digest('hex'));
assert.equal(new Set(hashes).size,algorithms.length);
const paper=image((x,y)=>Array(3).fill(234+(x+y)%5));
const dots=im=>{let n=0;for(let i=0;i<im.data.length;i+=4)if(im.data[i]!==255||im.data[i+1]!==255||im.data[i+2]!==255)n++;return n;};
assert(dots(run({...paper,data:paper.data.slice()}))>100);
for(const el073Algorithm of algorithms){
  const params=P.el073Preset(profile,'lowNoise',el073Algorithm);
  assert.equal(params.el073Algorithm,el073Algorithm);
  assert.equal(P.el073PresetName(profile,params),'lowNoise');
  assert.equal(dots(run({...paper,data:paper.data.slice()},params)),0,'near-white paper without dots: '+el073Algorithm);
  for(const ink of palette)assert.deepEqual([...colors(run(image(()=>ink),params))],[ink.join(',')],'native ink cannot be altered by cleanup');
  const lines=run(image((x,y)=>x===31||y===23?[0,0,0]:[236,236,236]),params);
  for(let y=0;y<48;y++)for(let x=0;x<64;x++){
    const i=(y*64+x)*4,v=x===31||y===23?0:255;
    assert.deepEqual([...lines.data.subarray(i,i+3)],[v,v,v],'one-pixel black lines remain intact');
  }
  assert.notDeepEqual(run(parity(),params).data,run(parity(),P.el073Preset(profile,'natural',el073Algorithm)).data);
}
assert.deepEqual(run(parity()).data,run(parity(),{grainSuppression:0}).data);
assert.deepEqual(run(parity(),{mode:'text',grainSuppression:100}).data,run(parity(),{mode:'text'}).data);
assert.deepEqual(run(parity(),{mode:'mono',grainSuppression:100}).data,run(parity(),{mode:'mono'}).data);
const pink=image(()=>[250,220,225]);
assert.deepEqual(run({...pink,data:pink.data.slice()}).data,run({...pink,data:pink.data.slice()},{grainSuppression:100}).data,'colored skin must not be mistaken for gray paper');
const legacy={...profile,family:'e6',profileId:'e6-p730010-compat-v1',inks:profile.inks.slice(0,6)};
assert.equal(P.profileTuning(legacy,{el073Algorithm:'opendisplay-atkinson'}).el073Algorithm,'q4');
assert.throws(()=>P.el073Preset(legacy,'lowNoise'),/Invalid effect preset/);
assert.equal(P.profileTuning(legacy,{el073Algorithm:'ac073-spec-fs'}).el073Algorithm,'q4');
assert.equal(P.profileTuning(legacy,{el073Algorithm:'ac073-spec-atkinson'}).el073Algorithm,'q4');
const specParams={el073Algorithm:'ac073-spec-fs'};
assert.equal(P.algorithmRevision(profile,specParams),'ac073-relative-v2');
assert.equal(P.algorithmRevision(profile,specParams,'mono'),null);
assert.equal(P.algorithmRevision(legacy,specParams),null);
const cleanParams={el073Algorithm:'ac073-spec-atkinson'};
assert.equal(P.algorithmRevision(profile,cleanParams),'ac073-relative-atkinson-v1');
assert.equal(P.algorithmRevision(profile,cleanParams,'mono'),null);
const reference=P.appearancePalette(profile,specParams);
assert.deepEqual(reference,[[49,40,56],[174,173,168],[146,61,62],[173,160,73],[57,63,104],[48,101,68],[160,83,65]]);
assert.equal(P.appearancePalette(profile),null,'default preview is unchanged');
assert.equal(P.appearancePalette(legacy,specParams),null);
assert.deepEqual(P.appearancePalette(profile,cleanParams),reference,'both reference kernels use the same optical palette');
const encoded=run(parity(),specParams),saved=encoded.data.slice(),appearance=P.appearancePreview(encoded,profile,specParams);
assert.deepEqual(encoded.data,saved,'appearance does not mutate export pixels');
assert.notDeepEqual(appearance.data,encoded.data);
const hair=image(()=>[123,153,207]);
function inkCount(im,rgb){let n=0;for(let i=0;i<im.data.length;i+=4)if(rgb.every((v,k)=>v===im.data[i+k]))n++;return n;}
const baseline=run({...hair,data:hair.data.slice()}),candidate=run({...hair,data:hair.data.slice()},specParams);
assert(inkCount(candidate,[0,255,0])<inkCount(baseline,[0,255,0])/4,'candidate reduces green in the known blue sample');
assert(inkCount(candidate,[0,0,255])>inkCount(baseline,[0,0,255]),'candidate keeps blue coverage');
const cleanHair=run({...hair,data:hair.data.slice()},cleanParams);
assert(inkCount(cleanHair,[0,255,0])<64*48*.01&&inkCount(cleanHair,[0,255,0])<inkCount(baseline,[0,255,0])/10,
  'reference Atkinson retains the large green reduction in the known blue patch');
const dark=image(()=>[35,38,43]);
assert(inkCount(run({...dark,data:dark.data.slice()},specParams),[255,255,255])>0);
assert.equal(inkCount(run({...dark,data:dark.data.slice()},cleanParams),[0,0,0]),64*48,'reference Atkinson removes speckles in the dark-neutral sample');
assert.equal(inkCount(run(image(()=>[240,248,255]),cleanParams),[255,255,255]),64*48,'documented tradeoff: the clean kernel may suppress the faintest blue highlight');
assert(inkCount(run(image(()=>[0,0,128]),cleanParams),[0,0,0])>0,'deep blue still differs from native pure blue');
const ice=run(image(()=>[240,248,255]),specParams);
assert(inkCount(ice,[0,0,255])>0,'ice-blue highlights must not enter the BW-only path');
assert.equal(inkCount(ice,[0,0,0]),0,'ice-blue highlights must not be replaced with black dots');
const deepBlue=run(image(()=>[0,0,128]),specParams);
assert(inkCount(deepBlue,[0,0,0])>64*48*.05,'deep blue needs a darker mixture than native blue');
assert(inkCount(deepBlue,[0,0,255])>64*48*.5,'deep blue keeps its blue hue');
assert.equal(inkCount(deepBlue,[0,255,0]),0,'deep blue must not become green');
const lightBlues=[[240,248,255],[226,241,255],[213,232,255],[195,217,255]];
const blueCoverage=lightBlues.map(rgb=>inkCount(run(image(()=>rgb),specParams),[0,0,255]));
assert(blueCoverage.every((n,i)=>n>0&&(!i||n>blueCoverage[i-1])),'pale-blue steps keep ordered coverage');
const anchors=image((x,y)=>x===0&&y===0?[135,206,235]:((x+y)%5?[255,255,255]:[0,0,255]));
const sourceAnchors=anchors.data.slice();run(anchors,specParams);
assert.deepEqual(anchors.data.subarray(4),sourceAnchors.subarray(4),'native blue/white proportions survive inside mixed RGB charts');
for(const ink of palette){
  const stripes=run(image(x=>x%2?[240,248,255]:ink),specParams);
  for(let y=0;y<48;y++)for(let x=0;x<64;x++){
    const q=(y*64+x)*4,rgb=[...stripes.data.subarray(q,q+3)];
    if(!(x%2))assert.deepEqual(rgb,ink,'native anchors stay exact beside pale blue');
    else{
      assert(['255,255,255','0,0,255'].includes(rgb.join(',')),'native anchor residual must not contaminate pale-blue neighbors');
    }
  }
}
const mixedProfile={...profile,width:128,height:64},redIce={width:128,height:64,data:new Uint8ClampedArray(128*64*4)};
for(let y=0;y<64;y++)for(let x=0;x<128;x++)redIce.data.set([...(x%2?[240,248,255]:[255,0,0]),255],(y*128+x)*4);
P.processProfile(redIce,mixedProfile,specParams);let neighboringBlue=0;
for(let y=0;y<64;y++)for(let x=0;x<128;x++){
  const q=(y*128+x)*4,rgb=[...redIce.data.subarray(q,q+3)];
  if(!(x%2))assert.deepEqual(rgb,[255,0,0]);
  else{assert(['255,255,255','0,0,255'].includes(rgb.join(',')));if(rgb[0]===0)neighboringBlue++;}
}
assert(neighboringBlue>0,'native red cannot turn neighboring pale-blue pixels orange');
assert.deepEqual(run(parity()).data,run(parity(),{el073Algorithm:'q4'}).data,'candidate is opt-in');
assert(dots(run(image(()=>[234,234,234]),{el073Algorithm:'opendisplay-fs'}))>100);
assert.equal(dots(run(image(()=>[234,234,234]),{el073Algorithm:'opendisplay-atkinson'})),0,'neutral regions use selected upstream kernel, not forced Bayer');
const upstream=global.OpenDisplayDither,originalDither=upstream.ditherImage;
try{
  global.OpenDisplayDither={...upstream,ditherImage(im,palette,options){
    const result=originalDither(im,palette,options);
    return palette===upstream.ColorScheme.MONO?{...result,indices:new Uint8Array(1)}:result;
  }};
  assert.throws(()=>run(image(()=>[234,234,234]),{el073Algorithm:'opendisplay-fs'}),/Invalid OpenDisplay neutral result/);
}finally{global.OpenDisplayDither=upstream;}
console.log('PASS AC073: C parity, seven inks, legacy colors, all algorithms, neutral backgrounds, transparent white and purple mixtures');
