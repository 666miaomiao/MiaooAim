const assert=require('node:assert/strict');
const crypto=require('node:crypto');
const P=require('../../web/image_processor.js');
require('../../web/opendisplay_dither.js');
const profile={id:58,width:600,height:448,family:'e7',profileId:'ac057tc1-7c-v1',inks:['black','white','red','yellow','blue','green','orange']};
const algorithms=['ac057-spec-fs','ac057-spec-atkinson'];
const palette=P.profilePalette(profile);
const optical=[[52,50,67],[172,172,171],[139,65,70],[173,156,65],[61,67,100],[50,104,74],[157,92,71]];
const image=fn=>{
  const data=new Uint8ClampedArray(600*448*4);
  for(let y=0;y<448;y++)for(let x=0;x<600;x++)data.set([...fn(x,y),255],(y*600+x)*4);
  return {width:600,height:448,data};
};
const hash=data=>crypto.createHash('sha256').update(data).digest('hex');
const clone=im=>({...im,data:im.data.slice()});
const run=(im,algorithm,extra={})=>P.processProfile(im,profile,{mode:'color',el073Algorithm:algorithm,...extra});
const inks=im=>{
  const counts=Array(7).fill(0);
  for(let i=0;i<im.data.length;i+=4){
    const k=palette.findIndex(c=>c.every((v,j)=>v===im.data[i+j]));assert(k>=0,'only semantic export inks');
    assert.equal(im.data[i+3],255);counts[k]++;
  }
  return counts;
};
assert.equal(P.profileDefaults(profile,'color').el073Algorithm,'q4','opt-in, not a silent default migration');
assert.equal(P.appearancePalette(profile,{}),null);
const raw=image((x,y)=>y<80?Array(3).fill(16+Math.floor(x*230/599)):y<160?[123,153,207]:y<240?[243,212,210]:y<320?[76,50,167]:[(x*17+y*11)%256,(x*7+y*23)%256,(x*31+y*3)%256]);
const hashes=new Set([hash(run(clone(raw),'q4').data)]);
const native=image((x,y)=>palette[(x+y)%7]);
for(const algorithm of algorithms){
  const params={el073Algorithm:algorithm};
  assert.deepEqual(P.appearancePalette(profile,params),optical);
  assert.equal(P.algorithmRevision(profile,params),algorithm.endsWith('atkinson')?'ac057-relative-atkinson-v1':'ac057-relative-fs-v1');
  assert.equal(P.algorithmRevision(profile,params,'mono'),null);
  assert.equal(P.profileTuning(profile,{...params,blueBoost:100}).blueBoost,0);
  assert.equal(P.el073Preset(profile,'lowNoise',algorithm).el073Algorithm,algorithm);
  assert.deepEqual(run(clone(native),algorithm).data,native.data,'native seven-color pixels stay exact');
  const transparent=image(()=>[255,0,0]);for(let i=3;i<transparent.data.length;i+=4)transparent.data[i]=0;
  assert.equal(inks(run(transparent,algorithm))[1],600*448,'transparent pixels composite to white');
  const gray=image(x=>Array(3).fill(Math.floor(x*255/599)));
  assert.equal(inks(run(gray,algorithm)).slice(2).reduce((a,b)=>a+b,0),0,'neutral ramp remains BW');
  const output=run(clone(raw),algorithm);inks(output);hashes.add(hash(output.data));
  const saved=output.data.slice(),preview=P.appearancePreview(output,profile,params);
  assert.deepEqual(output.data,saved,'appearance preview does not mutate export');
  assert.notDeepEqual(preview.data,output.data);
  const set=new Set(optical.map(c=>c.join(',')));
  for(let i=0;i<preview.data.length;i+=4)assert(set.has([...preview.data.subarray(i,i+3)].join(',')));
  const mixed=image((x,y)=>x<300?palette[(x+y)%7]:[123,153,207]);
  const before=mixed.data.slice();run(mixed,algorithm);
  for(let y=0;y<448;y++)assert.deepEqual(mixed.data.subarray(y*2400,y*2400+1200),before.subarray(y*2400,y*2400+1200),'native anchors survive beside non-native colors');
  const other={...profile,id:55,profileId:'ac073tc1-7c-v1'};
  assert.equal(P.profileTuning(other,params).el073Algorithm,'q4');
  assert.equal(P.appearancePalette(other,params),null);
  assert.notDeepEqual(P.appearancePalette(other,{el073Algorithm:'ac073-spec-fs'}),optical,'never reuse AC073 calibration');
}
assert.equal(hashes.size,3,'both candidate kernels differ from each other and the unchanged baseline');
for(const algorithm of ['ac073-spec-fs','ac073-spec-atkinson'])assert.equal(P.profileTuning(profile,{el073Algorithm:algorithm}).el073Algorithm,'q4');
console.log('PASS AC057 optical: final-spec D65 palette, opt-in revisions, native inks, alpha, gray protection, anchors, legal export and non-mutating appearance');
