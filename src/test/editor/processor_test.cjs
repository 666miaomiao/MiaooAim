const assert=require('node:assert/strict');
const fs=require('node:fs');
const vm=require('node:vm');
const crypto=require('node:crypto');
const P=require('../../web/image_processor.js');
let count=0;
const test=(name,fn)=>{fn();count++;console.log('PASS '+name);};
const image=(w,h,fn)=>{const data=new Uint8ClampedArray(w*h*4);for(let y=0;y<h;y++)for(let x=0;x<w;x++)data.set(fn(x,y),(y*w+x)*4);return {width:w,height:h,data};};
const process=(im,opts)=>P.process({...im,data:im.data.slice()},opts).data;
const hash=data=>crypto.createHash('sha256').update(data).digest('hex');
const colors=data=>new Set(Array.from({length:data.length/4},(_,i)=>Array.from(data.slice(i*4,i*4+4)).join(',')));
const mean=data=>{let s=0;for(let i=0;i<data.length;i+=4)s+=data[i]/255;return s/(data.length/4);};
test('defaults and bounded numeric input',()=>{
  assert.equal(P.defaults().contrast,100);assert.equal(P.defaults().shadows,0);assert.equal(P.defaults('text').dither,0);
  assert.equal(P.tuning({contrast:null}).contrast,100);assert.equal(P.tuning({brightness:999}).brightness,80);
  assert.equal(P.tuning({grainSuppression:999}).grainSuppression,100);
  assert.equal(P.tuning({sharp:99,dither:150,shadows:60},'text').sharp,0);
});
test('legacy color golden and repeatability',()=>{
  const im=image(64,64,(x,y)=>[x*4,y*4,(x*3+y*5)%256,255]);
  assert.equal(hash(process(im,{mode:'color'})),'dc6a7b42108eb5029d50676a8ed51b25d932a377fb0eaa8ca744552dcc52f4fb');
  assert.equal(hash(process(im,{mode:'color'})),hash(process(im,{mode:'color'})));
});
for(const mode of ['color','mono','text']){
  test(mode+' black/white endpoints and transparent white',()=>{
    const im=image(20,10,(x)=>x<5?[0,0,0,255]:x<10?[255,255,255,255]:[255,0,0,0]);
    const out=process(im,{mode,shadows:100});
    for(let y=0;y<10;y++)for(let x=0;x<20;x++)assert.deepEqual([...out.slice((y*20+x)*4,(y*20+x+1)*4)],x<5?[0,0,0,255]:[255,255,255,255]);
  });
  test(mode+' palette and no gray tint',()=>{
    const im=image(96,80,(x,y)=>[(x*11)%256,(y*17)%256,(x+y)*3%256,255]);
    const out=process(im,{mode});
    const allowed=mode==='color'?['0,0,0,255','255,255,255,255','192,57,43,255','210,165,24,255']:['0,0,0,255','255,255,255,255'];
    assert.ok([...colors(out)].every(c=>allowed.includes(c)));
    const gray=process(image(96,80,(x)=>[x*2,x*2,x*2,255]),{mode});
    assert.ok([...colors(gray)].every(c=>c==='0,0,0,255'||c==='255,255,255,255'));
  });
}
test('solid ink patches stay single-color across color paths',()=>{
  const e6={id:49,width:32,height:32,family:'e6',profileId:'e6-gdeh037e01-v1',inks:['black','white','red','yellow','blue','green']};
  const samples=[
    [[17,17,17],[0,0,0]],[[245,245,245],[255,255,255]],
    [[196,36,28],[196,36,28]],[[255,232,0],[255,232,0]],
    [[20,80,185],[20,80,185]],[[40,150,90],[40,150,90]],
  ];
  for(const [input,expected] of samples){
    const im=image(32,32,()=>[...input,255]);P.processProfile(im,e6,{mode:'color'});
    assert.deepEqual(colors(im.data),new Set([[...expected,255].join(',')]));
  }
  for(const [input,expected] of [
    [[17,17,17],[0,0,0]],[[245,245,245],[255,255,255]],
    [[192,57,43],[192,57,43]],[[210,165,24],[210,165,24]],
    [[196,36,28],[192,57,43]],[[255,232,0],[210,165,24]],
  ]){
    const im=image(32,32,()=>[...input,255]);P.process(im,{mode:'color'});
    assert.deepEqual(colors(im.data),new Set([[...expected,255].join(',')]));
  }
});
test('mono shadows lift dark tones without changing endpoints',()=>{
  let previous=-1;
  for(const v of [0,16,32,64,96,128,192,224,255]){
    const im=image(96,96,()=>[v,v,v,255]);
    const base=mean(process(im,{mode:'mono'})),lift=mean(process(im,{mode:'mono',shadows:100}));
    assert.ok(base>=previous);assert.ok(lift>=base-.003);previous=base;
    if(v===0||v===255)assert.equal(base,lift);
  }
});
test('text has no diffusion, sharpening or shadow effects',()=>{
  const im=image(256,12,x=>[x,x,x,255]);
  const out=process(im,{mode:'text',dither:160,sharp:100,shadows:100});
  for(let y=0;y<12;y++)for(let x=0;x<256;x++)assert.equal(out[(y*256+x)*4],x<128?0:255);
});
test('perceptual four-color path keeps device palette and neutral tones',()=>{
  const im=image(96,48,(x,y)=>{
    if(y<8)return [255,0,0,255];
    if(y<16)return [255,255,0,255];
    if(y<32)return [x*2,x*2,x*2,255];
    return [(x*17)%256,(y*29)%256,(x*7+y*11)%256,255];
  });
  const out=process(im,{mode:'color',inks:['black','white','red','yellow'],dotPattern:'perceptual'});
  const allowed=['0,0,0,255','255,255,255,255','192,57,43,255','210,165,24,255'];
  assert.ok([...colors(out)].every(c=>allowed.includes(c)));
  for(let y=16;y<32;y++)for(let x=0;x<96;x++){
    const p=(y*96+x)*4;assert.equal(out[p],out[p+1]);assert.equal(out[p],out[p+2]);
  }
  for(let y=0;y<8;y++)for(let x=0;x<96;x++){const p=(y*96+x)*4;assert.deepEqual([...out.slice(p,p+4)],[192,57,43,255]);}
  for(let y=8;y<16;y++)for(let x=0;x<96;x++){const p=(y*96+x)*4;assert.deepEqual([...out.slice(p,p+4)],[210,165,24,255]);}
});
test('reference hybrid uses bounded CIEDE2000 and preserves ink anchors',()=>{
  assert.ok(Math.abs(P.deltaE2000([50,2.6772,-79.7751],[50,0,-82.7485])-2.0425)<.0001);
  const im=image(96,64,(x,y)=>{
    if(y<8)return [0,0,0,255];
    if(y<16)return [255,255,255,255];
    if(y<24)return [255,0,0,255];
    if(y<32)return [255,255,0,255];
    if(y<48)return [x*2,x*2,x*2,255];
    return [(x*17)%256,(y*29)%256,(x*7+y*11)%256,255];
  });
  const opts={mode:'color',inks:['black','white','red','yellow'],dotPattern:'hybrid'};
  const out=process(im,opts),again=process(im,opts);
  assert.equal(hash(out),hash(again));
  assert.ok([...colors(out)].every(c=>['0,0,0,255','255,255,255,255','192,57,43,255','210,165,24,255'].includes(c)));
  for(let y=0;y<48;y++)for(let x=0;x<96;x++){
    const p=(y*96+x)*4,pixel=[...out.slice(p,p+4)];
    if(y<32)assert.deepEqual(pixel,[[0,0,0,255],[255,255,255,255],[192,57,43,255],[210,165,24,255]][y>>3]);
    else {assert.equal(pixel[0],pixel[1]);assert.equal(pixel[1],pixel[2]);}
  }
  assert.notEqual(hash(out),hash(process(im,{...opts,dotPattern:'perceptual'})));
  const warm=image(96,96,()=>[190,181,164,255]);
  const countWarm=data=>{let count=0;for(let i=0;i<data.length;i+=4)if(data[i]===192||data[i]===210)count++;return count;};
  assert.ok(countWarm(process(warm,{...opts,neutralProtection:50}))<countWarm(process(warm,opts)));
});
test('ID52 appearance palette never mutates native output pixels',()=>{
  const profile={id:52,width:4,height:1,family:'bwry',inks:['black','white','red','yellow']};
  const im=image(4,1,x=>[[0,0,0,255],[255,255,255,255],[192,57,43,255],[210,165,24,255]][x]);
  const native=im.data.slice(),mapped=P.appearancePreview(im,profile);
  assert.deepEqual([...mapped.data],[67,62,60,255,177,173,169,255,129,61,52,255,212,138,64,255]);
  assert.deepEqual([...im.data],[...native]);
  assert.equal(P.appearancePreview(im,{...profile,id:51}),null);
  assert.deepEqual(P.profilePalette(profile),[[0,0,0],[255,255,255],[192,57,43],[210,165,24]]);
});
test('ID52 shadow compensation is opt-in and reversible',()=>{
  const profile={id:52,width:256,height:64,family:'bwry',profileId:'huawei-a1-202511-jd79665-v1',inks:['black','white','red','yellow']};
  const source=image(256,64,(x,y)=>y<56?[x,x,x,255]:[[0,0,0,255],[255,255,255,255],[255,0,0,255],[255,255,0,255]][Math.floor(x/64)]);
  const render=dotPattern=>P.processProfile({...source,data:source.data.slice()},profile,{mode:'color',dotPattern}).data;
  const base=render('hybrid'),lift=render('hybridLift');
  const fraction=(data,start)=>{let white=0,total=0;for(let y=0;y<56;y++)for(let x=start;x<start+16;x++){const p=(y*256+x)*4;if(data[p]===255)white++;total++;}return white/total;};
  const baseline=[32,80,128,176,224].map(x=>fraction(base,x));
  const compensated=[32,80,128,176,224].map(x=>fraction(lift,x));
  assert.ok(compensated[1]>baseline[1]+.1&&compensated[2]>baseline[2]+.15);
  assert.ok(compensated.every((value,i)=>i===0||value>=compensated[i-1]));
  assert.ok([...colors(lift)].every(c=>['0,0,0,255','255,255,255,255','192,57,43,255','210,165,24,255'].includes(c)));
  for(let x=0;x<256;x++){const p=(60*256+x)*4;assert.deepEqual([...lift.slice(p,p+4)],[[0,0,0,255],[255,255,255,255],[192,57,43,255],[210,165,24,255]][Math.floor(x/64)]);}
  assert.equal(hash(base),hash(render('hybrid')));
  const other={...profile,id:34,profileId:'jd79665-v1'};
  const otherImage=()=>({...source,data:source.data.slice()});
  assert.equal(hash(P.processProfile(otherImage(),other,{mode:'color',dotPattern:'hybridLift'}).data),
               hash(P.processProfile(otherImage(),other,{mode:'color',dotPattern:'hybrid'}).data));
});
test('ID52 pre-noise control preserves ink coverage and old output at zero',()=>{
  const profile={id:52,width:192,height:192,family:'bwry',profileId:'huawei-a1-202511-jd79665-v1',inks:['black','white','red','yellow']};
  const other={...profile,id:51,profileId:'huawei-a1-jd79665-v1'};
  const counts=data=>{
    const counts=[0,0,0,0],ink=i=>data[i*4]===0?0:data[i*4]===255?1:data[i*4]===192?2:3;
    for(let i=0;i<192*192;i++)counts[ink(i)]++;
    return counts;
  };
  assert.equal(P.profileDefaults(profile,'color').grainSuppression,70);
  assert.equal(P.profileDefaults(other,'color').grainSuppression,0);
  for(const color of [[170,120,100],[190,181,164],[128,128,128]]){
    const source=image(192,192,()=>[...color,255]);
    const render=(panel,grainSuppression)=>P.processProfile({...source,data:source.data.slice()},panel,{mode:'color',grainSuppression}).data;
    const original=render(profile,0),softened=render(profile,70),a=counts(original),b=counts(softened);
    assert.equal(hash(original)===hash(softened),color[0]===128);
    for(let ink=0;ink<4;ink++)assert.ok(Math.abs(a[ink]-b[ink])<source.width*source.height*.03);
    assert.equal(hash(softened),hash(render(profile,70)));
    assert.equal(hash(original),hash(P.process({...source,data:source.data.slice()},{mode:'color',inks:profile.inks,dotPattern:'hybrid',panelId:52,grainSuppression:0}).data));
    assert.equal(hash(render(other,0)),hash(render(other,100)));
  }
});
test('invalid images are bounded',()=>{
  assert.throws(()=>P.process({width:0,height:1,data:[]}));
  assert.throws(()=>P.process({width:800,height:480,data:[]}));
  assert.throws(()=>P.process({width:99999,height:99999,data:[]}));
});
test('crop covers panel, clamps center, and follows rotation',()=>{
  for(const rot of [0,90,180,270])for(const zoom of [1,2,4])for(const [cx,cy] of [[0,0],[1,1],[.5,.5]]){
    const c=P.crop(1280,960,800,480,{fit:'cover',rot,zoom,cx,cy});
    assert.ok(c.cx*c.sw-c.cw/2>=-.0001&&c.cx*c.sw+c.cw/2<=c.sw+.0001);
    assert.ok(c.cy*c.sh-c.ch/2>=-.0001&&c.cy*c.sh+c.ch/2<=c.sh+.0001);
    assert.ok(Math.abs(c.cw/c.ch-800/480)<1e-9);assert.equal(c.sw,rot%180?960:1280);
  }
  const c=P.crop(1280,960,800,480,{fit:'contain'});assert.equal(c.dx,80);assert.equal(c.dw,640);assert.equal(c.dh,480);
});
test('worker protocol matches synchronous processing and reports errors',()=>{
  let result;
  const context={Uint8ClampedArray,Float32Array,Uint8Array,Math,console};context.self={postMessage:r=>result=r};
  vm.createContext(context);vm.runInContext(fs.readFileSync(require.resolve('../../web/image_processor.js'),'utf8'),context);
  const im=image(32,32,(x,y)=>[x*7,y*7,50,255]);
  context.self.onmessage({data:{epoch:2,revision:7,width:32,height:32,buffer:im.data.slice().buffer,options:{mode:'color'}}});
  assert.equal(result.epoch,2);assert.equal(result.revision,7);assert.equal(hash(new Uint8ClampedArray(result.buffer)),hash(process(im,{mode:'color'})));
  context.self.onmessage({data:{epoch:2,revision:8,width:0,height:0,buffer:new ArrayBuffer(0)}});assert.ok(result.error);assert.equal(result.revision,8);
});
console.log(`${count} processor tests passed`);
