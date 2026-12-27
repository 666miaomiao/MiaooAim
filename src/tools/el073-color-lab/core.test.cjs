const test=require('node:test'),assert=require('node:assert/strict'),path=require('node:path');
const {prepare,root,hash}=require('./prepare.cjs');
let C,F,libraries;
test.before(async()=>{
  const p=await prepare();C=await import('./core.mjs');F=await import('./fixtures.mjs');
  libraries={baseline:require(path.join(root,'web/image_processor.js')),...Object.fromEntries(Object.entries(p.packages).map(([key,v])=>[key,require(path.join(v.packageRoot,v.commonjs))]))};
});
test('image contract rejects invalid geometry, data and non-composited alpha',async()=>{
  for(const im of [null,{width:0,height:1,data:new Uint8ClampedArray()},
    {width:800,height:481,data:new Uint8ClampedArray(800*481*4)},
    {width:2,height:2,data:new Uint8ClampedArray(15)},
    {width:1,height:1,data:new Uint8ClampedArray([0,0,0,0])}])
    await assert.rejects(C.processCandidate(im,'baseline-natural',libraries),/contract|Composite/);
  await assert.rejects(C.processCandidate(F.fixtures(32,24)[1],'wrong',libraries),/Unknown/);
});
test('every candidate preserves the same six native inks and fine lines',async()=>{
  for(const im of [F.fixtures(96,72)[0],F.fixtures(96,72)[3]])for(const p of C.PROFILES){
    const r=await C.processCandidate(im,p.id,libraries);assert.equal(r.passthrough,true);
    assert.deepEqual(C.renderIndices(r.indices),im.data,p.id);
  }
});
test('real kernels use semantic ink names, not another firmware wire order',async()=>{
  const im=F.fixtures(96,72)[0];
  for(const id of ['opendisplay-control','epdoptimize-control']){
    const r=await C.processCandidate(im,id,libraries,{raw:true});assert.equal(r.passthrough,false);
    assert.deepEqual(C.renderIndices(r.indices),im.data,id);
  }
});
test('mixed images are deterministic, immutable and return only native inks',async()=>{
  const im=F.fixtures(64,48)[1],before=hash(im.data);
  for(const p of C.PROFILES){
    const a=await C.processCandidate(im,p.id,libraries),b=await C.processCandidate(im,p.id,libraries);
    assert.equal(a.passthrough,false);assert.equal(a.indices.length,64*48);
    assert.deepEqual(a.indices,b.indices,p.id);assert.equal(hash(im.data),before);
    assert.equal(C.renderIndices(a.indices).length,im.data.length);
  }
});
test('native and reference views derive from one identical index buffer',()=>{
  const indices=Uint8Array.from([0,1,2,3,4,5]),before=indices.slice();
  const native=C.renderIndices(indices),appearance=C.renderIndices(indices,C.REFERENCE);
  assert.deepEqual(indices,before);assert.notDeepEqual(native,appearance);
  assert.throws(()=>C.renderIndices(Uint8Array.from([6])),/Illegal/);
});
