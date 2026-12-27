const assert=require('node:assert/strict');
const P=require('../../web/image_processor.js');require('../../web/opendisplay_dither.js');
const profile={id:55,width:64,height:48,family:'e7',profileId:'ac073tc1-7c-v1',inks:['black','white','red','yellow','blue','green','orange']};
const palette=P.profilePalette(profile),algorithms=['ac073-spec-fs','ac073-spec-atkinson'];
function image(fn){
  const data=new Uint8ClampedArray(64*48*4);
  for(let y=0;y<48;y++)for(let x=0;x<64;x++)data.set([...fn(x,y),255],(y*64+x)*4);
  return {width:64,height:48,data};
}
function run(rgb,algorithm,blueBoost){
  return P.processProfile(image(typeof rgb==='function'?rgb:()=>rgb),profile,{el073Algorithm:algorithm,...(blueBoost===undefined?{}:{blueBoost})});
}
function count(im,ink){let n=0;for(let q=0;q<im.data.length;q+=4)if(palette[ink].every((v,k)=>im.data[q+k]===v))n++;return n;}
const fixture=(x,y)=>[(x*17+y*11)%256,(x*7+y*23)%256,(x*31+y*3)%256];
for(const algorithm of algorithms){
  const params={el073Algorithm:algorithm,blueBoost:60},baseRevision=P.algorithmRevision(profile,{el073Algorithm:algorithm});
  assert.equal(P.algorithmRevision(profile,params),baseRevision+'-blue-v1');
  assert.equal(P.algorithmRevision(profile,{...params,blueBoost:0}),baseRevision);
  assert.equal(P.algorithmRevision(profile,params,'mono'),null);
  assert.deepEqual(run(fixture,algorithm,0).data,run(fixture,algorithm).data,'zero is byte-identical');
  assert.notDeepEqual(run(fixture,algorithm,60).data,run(fixture,algorithm,0).data);
  for(const [value,expected] of [[null,0],['60',60],[NaN,0],[Infinity,0],[-10,0],[200,100]]){
    assert.equal(P.profileTuning(profile,{...params,blueBoost:value}).blueBoost,expected);
    assert.deepEqual(run(fixture,algorithm,value).data,run(fixture,algorithm,expected).data);
  }
  for(const ink of palette)assert.deepEqual(run(ink,algorithm,100).data,image(()=>ink).data,'native ink remains unchanged');
  const anchors=image((x,y)=>x%3?palette[y%7]:[123,153,207]),source=anchors.data.slice();
  P.processProfile(anchors,profile,params);
  for(let y=0;y<48;y++)for(let x=0;x<64;x++)if(x%3){
    const q=(y*64+x)*4;assert.deepEqual(anchors.data.subarray(q,q+4),source.subarray(q,q+4));
  }
  // These constant images must bypass compensation, including saturated dark blue.
  for(const rgb of [[32,36,42],[140,140,140],[240,248,255],[249,219,213],[242,86,157],
    [220,190,20],[180,30,20],[50,150,80],[0,180,200],[30,160,170],[76,50,167],[128,0,255],[0,0,128]]){
    assert.deepEqual(run(rgb,algorithm,100).data,run(rgb,algorithm,0).data,'protected color '+rgb);
  }
  const hair=[123,153,207],coverage=[0,30,60,100].map(v=>count(run(hair,algorithm,v),4));
  assert(coverage.every((v,i)=>!i||v>coverage[i-1]),'blue density increases with the requested strength');
  assert(coverage[2]-coverage[0]>64*48*.05,'mid-strength has a visible coverage change');
  assert(count(run(hair,algorithm,60),5)<64*48*.01,'no substantial green contamination in the known blue sample');
  assert(count(run([0,0,128],algorithm,100),0)>0,'deep blue cannot collapse to native blue');
  const transparent=image(()=>[123,153,207]);for(let q=3;q<transparent.data.length;q+=4)transparent.data[q]=0;
  P.processProfile(transparent,profile,params);assert.equal(count(transparent,1),64*48);
  const out=run(fixture,algorithm,100);
  for(let q=0;q<out.data.length;q+=4){
    assert.equal(out.data[q+3],255);assert(palette.some(c=>c.every((v,k)=>v===out.data[q+k])));
  }
}
for(const algorithm of ['q4','opendisplay-fs','opendisplay-atkinson']){
  assert.equal(P.profileTuning(profile,{el073Algorithm:algorithm,blueBoost:100}).blueBoost,0);
  assert.deepEqual(run(fixture,algorithm,100).data,run(fixture,algorithm,0).data,'unrelated algorithm is unchanged');
}
for(const mode of ['mono','text']){
  const input=image(fixture),params={mode,el073Algorithm:'ac073-spec-fs'};
  assert.equal(P.profileTuning(profile,{...params,blueBoost:100},mode).blueBoost,0);
  const a=P.processProfile({...input,data:input.data.slice()},profile,params);
  const b=P.processProfile({...input,data:input.data.slice()},profile,{...params,blueBoost:100});
  assert.deepEqual(a.data,b.data);
}
const legacy={...profile,family:'e6',profileId:'e6-p730010-compat-v1',inks:profile.inks.slice(0,6)};
assert.equal(P.profileTuning(legacy,{el073Algorithm:'ac073-spec-fs',blueBoost:100}).blueBoost,0);
assert.equal(P.el073Preset(profile,'natural','ac073-spec-fs').blueBoost,0);
assert.equal(P.el073PresetName(profile,{...P.el073Preset(profile,'natural','ac073-spec-fs'),blueBoost:60}),'custom');
console.log('PASS AC073 blue boost: opt-in identity, dose, hue boundaries, native anchors, transparency, validation and mode isolation');
