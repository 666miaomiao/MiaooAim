const assert=require('node:assert/strict'),fs=require('node:fs'),vm=require('node:vm'),crypto=require('node:crypto');
const P=require('../../web/image_processor.js');
const statuses=JSON.parse(fs.readFileSync(process.argv[2]||'output/host-tests/image-profiles.json','utf8').replace(/^\uFEFF/,''));
const scope={self:{}};vm.runInNewContext(fs.readFileSync('test/editor/fixtures/legacy_processor.js','utf8'),scope);
const hash=d=>crypto.createHash('sha256').update(d).digest('hex');
let count=0;const test=(name,fn)=>{fn();count++;console.log('PASS '+name);};
const image=(w,h,gray=false)=>{const d=new Uint8ClampedArray(w*h*4);for(let y=0;y<h;y++)for(let x=0;x<w;x++){const i=(y*w+x)*4,v=Math.round(x*255/(w-1));d[i]=v;d[i+1]=gray?v:y*29%256;d[i+2]=gray?v:(x*7+y*11)%256;d[i+3]=255;}return {width:w,height:h,data:d};};
const profile=id=>P.profileFromStatus(statuses.find(s=>s.panel===id));
const boardPhotos=[
  {p:{...profile(26),gray16:true},mode:'gray16',kind:1},
  {p:{...profile(61),gray16:true},mode:'gray16',kind:2},
  {p:{...profile(61),gray16:true,hinkPortrait:true},mode:'hinkPortrait',kind:3},
  {p:{...profile(0),bwrPhotoV1:true,bwrPhotoV2:true},mode:'bwrV1',kind:4},
  {p:{...profile(36),bwrPhotoV2:true},mode:'bwrV2',kind:5}
];
test('canvas photo assets pack odd widths across row boundaries and respect capability gates',()=>{
  const im=image(3,3,true);
  for(let i=0;i<9;i++)im.data.fill(i%2?255:0,i*4,i*4+3);
  for(const {p,mode,kind} of boardPhotos){
    assert(P.boardPhotoModes(p).some(choice=>choice.mode===mode&&choice.kind===kind));
    const actual=P.processBoardPhoto(im,p,mode);
    assert.equal(actual.kind,kind);
    assert.deepEqual([...actual.codes],kind<=3?[15,15,15,15,0]:[112,112,112,112,112]);
  }
  assert.deepEqual(P.boardPhotoModes(profile(37)),[]);
  assert.throws(()=>P.boardPhotoPalette(6));
  assert.throws(()=>P.processBoardPhoto(im,profile(37),'gray4'));
  assert.throws(()=>P.processBoardPhoto(im,{...profile(26),gray16:false},'gray16'));
  assert.throws(()=>P.processBoardPhoto(im,{...profile(61),gray16:true,hinkPortrait:false},'hinkPortrait'));
  assert.throws(()=>P.processBoardPhoto(im,{...profile(0),bwrPhotoV1:false,bwrPhotoV2:true},'bwrV1'));
});
test('canvas brightness and contrast match the editor for the same source samples without changing them',()=>{
  // Top row is an edge in both images, including for the ID26 smoothing kernel.
  const im={width:5,height:1,data:Uint8ClampedArray.of(0,0,0,255,76,102,145,255,192,57,43,255,168,168,168,255,19,200,35,0)};
  const original=im.data.slice(), params={brightness:17,contrast:136};
  for(const {p,mode,kind} of boardPhotos){
    const frame={width:p.width,height:p.height,data:new Uint8ClampedArray(p.width*p.height*4)};
    frame.data.set(im.data);
    const native=P.processProfile(frame,p,{...params,mode});
    const {codes}=P.processBoardPhoto(im,p,mode,params);
    const palette=P.boardPhotoPalette(kind);
    for(let i=0;i<im.width;i++){
      const code=(codes[i>>1]>>(i%2?0:4))&15;
      assert.deepEqual(palette[code],[...native.data.slice(4*i,4*i+3)]);
    }
    assert.notDeepEqual(codes,P.processBoardPhoto(im,p,mode,{brightness:-40,contrast:70}).codes);
    assert.deepEqual(im.data,original);
  }
});
test('ID61 paper estimate is stable, preview-only and confined to V2 photos',()=>{
  const p={...profile(61),gray16:true}, im=image(648,480,true);
  for(let i=0;i<648*480;i++)im.data.fill(17*(Math.floor(i/648)%16),4*i,4*i+3);
  const original=im.data.slice(), out=P.appearancePreview(im,p,{},'gray16');
  assert.deepEqual(im.data,original);assert.deepEqual(out.data,P.appearancePreview(im,p,{},'gray16').data);
  for(const [n,expected] of [[0,45],[15,172]]){
    for(let x=0;x<648;x++)assert.equal(out.data[4*(648*n+x)],expected);
  }
  const mids=new Set();for(let x=0;x<648;x++)mids.add(out.data[4*(648*8+x)]);
  assert(mids.size>15);
  assert.equal(P.appearancePreview(im,p,{},'mono'),null);
  assert.equal(P.appearancePreview(im,{...p,gray16:false},{},'gray16'),null);
  assert.equal(P.appearancePreview(im,{...p,id:26},{},'gray16'),null);
  assert.equal(P.appearancePreview(im,p,{},'hinkPortrait'),null);
  const soft={...p,hinkPortrait:true};
  assert.deepEqual(P.processProfile({...im,data:im.data.slice()},soft,{mode:'hinkPortrait'}).data,
                   P.processProfile({...im,data:im.data.slice()},soft,{mode:'gray16'}).data);
  assert.equal(P.algorithmRevision(soft,{},'hinkPortrait'),'a51-portrait-lift-v1');
  assert.notDeepEqual(P.appearancePreview(im,soft,{},'hinkPortrait').data,out.data);
});
test('ID61 workspace V2 negotiates firmware support and matches the manual trial at default settings',()=>{
  const im=image(648,480,true);
  for(let i=0;i<648*480;i++)im.data.fill((i%16)*17,i*4,i*4+3);
  im.data[3]=0;
  const packed=P.gray61PhotoBytes({...im,data:im.data.slice()});
  assert.equal(packed.length,155520);
  for(let i=0;i<648*480;i++)assert.equal((packed[i>>1]>>(i%2?0:4))&15,i?i%16:15);
  assert.throws(()=>P.gray61PhotoBytes(image(400,300)));
  assert(!profile(61).gray16);
  const status=structuredClone(statuses.find(s=>s.panel===61));
  status.image_profile.photo_gray_levels=16;
  assert(!P.profileFromStatus(status).gray16);
  status.image_profile.photo_gray_version=2;
  const p=P.profileFromStatus(status);assert(p.gray16);
  assert.equal(P.algorithmRevision(p,{},'gray16'),'a51-gray16-v2');
  const out=P.processProfile(im,p,{mode:'gray16'}).data;
  for(let i=0;i<648*480;i++)assert.equal(out[i*4],((packed[i>>1]>>(i%2?0:4))&15)*17);
  assert(!P.profileFromStatus({...status,panel:30}).gray16);
  assert(!P.profileFromStatus({...status,panel_width:600}).gray16);
});
test('HINK ID0 preview maps the adjusted frame once for each waveform',()=>{
  const raw=structuredClone(statuses.find(s=>s.panel===0));
  Object.assign(raw.image_profile,{bwr_photo_version:2,bwr_photo_v1:true});
  const p=P.profileFromStatus(raw), params={brightness:-80,contrast:142};
  const native=P.bwr42PhotoPalette();
  for(const mode of ['bwrV1','bwrV2']){
    const colors=P.appearancePalette(p,params,mode);
    assert.equal(colors.length,16);assert.deepEqual(colors[0],colors[8]);
    const im=image(400,300,true);
    im.data.set([255,255,255,255],0);
    P.processProfile(im,p,{...params,mode});
    assert.deepEqual([...im.data.slice(0,3)],[219,219,219]);
    const pixel=P.appearancePreview(im,p,params,mode).data.slice(0,3);
    assert.deepEqual([...pixel],colors[1]);assert(pixel[0]<180);
    for(let c=0;c<16;c++)im.data.set([...native[c],255],c*4);
    const encoded=im.data.slice(), mapped=P.appearancePreview(im,p,params,mode);
    for(let c=0;c<16;c++)assert.deepEqual([...mapped.data.slice(c*4,c*4+3)],colors[c]);
    assert.deepEqual(im.data,encoded);
    assert.deepEqual(P.appearancePreview(im,p,{},mode).data,mapped.data);
    assert.equal(P.appearancePalette({...p,id:36},params,mode),null);
    assert.equal(P.appearancePalette({...p,bwrPhotoV1:false,bwrPhotoV2:false},params,mode),null);
  }
  assert.notDeepEqual(P.appearancePalette(p,params,'bwrV1'),P.appearancePalette(p,params,'bwrV2'));
  assert.equal(P.appearancePalette(p,params,'color'),null);
});
test('SSD1619 tricolor photos keep neutrals on the black ramp and pack both native ink ramps',()=>{
  const im=image(400,300,true);
  const read=(bytes,i)=>(bytes[i>>1]>>(i%2?0:4))&15;
  const neutral=P.bwr42PhotoBytes(im);
  for(let i=0;i<400*300;i++)assert.equal(read(neutral,i),Math.round(7*(255-im.data[4*i])/255));
  for(let i=0;i<16;i++){
    const ink=i<8?[0,0,0]:[192,57,43];
    im.data.set([...ink.map(c=>Math.round(255-(255-c)*(i%8)/7)),255],4*i);
  }
  im.data.set([192,57,43,0],64);
  im.data.set([192,57,43,128],68);
  const bytes=P.bwr42PhotoBytes(im);assert.equal(bytes.length,60000);
  for(let i=0;i<16;i++)assert.equal(read(bytes,i),i===8?0:i);
  assert.equal(read(bytes,16),0);assert.equal(read(bytes,17),12);
  assert.throws(()=>P.bwr42PhotoBytes(image(200,200)));
});
test('ID26 photo support is advertised explicitly and produces 16 opaque PNG shades',()=>{
  const status=structuredClone(statuses.find(s=>s.panel===26));
  delete status.image_profile.photo_gray_levels;
  assert.throws(()=>P.processProfile(image(400,300,true),P.profileFromStatus(status),{mode:'gray16'}));
  status.image_profile.photo_gray_levels=16;
  const profile=P.profileFromStatus(status);
  assert.equal(P.algorithmRevision(profile,{},'gray16'),'id26-paper-photo-v1');
  const input=image(400,300,true);
  for(let p=0;p<input.data.length;p+=4){const g=((p/4)%16)*17;input.data[p]=input.data[p+1]=input.data[p+2]=g;}
  input.data[3]=0;
  const {data}=P.processProfile(input,profile,{mode:'gray16'});
  assert.equal(data[0],255);assert.equal(data[4*16],0);assert.equal(data[4*15],255);
  assert(data[4*8]>8*17,'midtones must compensate the measured dark panel response');
  for(let p=0;p<data.length;p+=4){assert.equal(data[p]%17,0);assert.equal(data[p+1],data[p]);assert.equal(data[p+2],data[p]);assert.equal(data[p+3],255);}
  const pixels=data.slice(), preview=P.appearancePreview(input,profile,{},'gray16');
  assert.deepEqual(data,pixels);assert.notDeepEqual(preview.data,data);
  assert.equal(P.appearancePreview(input,profile,{},'mono'),null);
  const native=image(400,300,true), trial=P.gray42PhotoBytes({...native,data:native.data.slice()},26);
  const out=P.processProfile(native,profile,{mode:'gray16'});
  for(let i=0;i<400*300;i++)assert.equal(out.data[4*i],17*((trial[i>>1]>>(i%2?0:4))&15));
  const ordinary=image(400,300,true);assert.deepEqual(P.gray42PhotoBytes({...ordinary,data:ordinary.data.slice()},35),P.gray42PhotoBytes(ordinary));
  assert(!P.profileFromStatus({...status,panel:40}).gray16);
});
test('all production descriptors validate including logical RAM sizes',()=>{assert.deepEqual(statuses.map(s=>s.panel).sort((a,b)=>a-b),JSON.parse(fs.readFileSync('config/panels.json','utf8')).panels.map(p=>p.id).sort((a,b)=>a-b));for(const s of statuses)assert.ok(P.profileFromStatus(s));assert.equal(profile(47).width,128);assert.equal(profile(47).height,250);assert.equal(profile(49).width,480);assert.equal(profile(49).height,720);assert.equal(profile(50).width,152);assert.equal(profile(50).height,296);assert.equal(profile(51).width,768);assert.equal(profile(51).height,552);assert.equal(profile(51).profileId,'huawei-a1-jd79665-v1');assert.equal(profile(52).width,768);assert.equal(profile(52).height,552);assert.equal(profile(52).profileId,'huawei-a1-202511-jd79665-v1');assert.equal(profile(53).width,768);assert.equal(profile(53).height,552);assert.equal(profile(53).profileId,'huawei-a0-jd79665-candidate-v1');assert.equal(profile(54).width,800);assert.equal(profile(54).height,480);assert.equal(profile(54).profileId,'e6-el073tf1-v1');assert.equal(profile(54).family,'e6');assert.equal(profile(55).profileId,'ac073tc1-7c-v1');assert.equal(profile(55).width,800);assert.equal(profile(55).height,480);assert.equal(profile(55).family,'e7');assert.notEqual(profile(51).profileId,profile(52).profileId);assert.notEqual(profile(52).profileId,profile(53).profileId);assert.notEqual(profile(34).profileId,profile(37).profileId);assert.notEqual(profile(44).profileId,profile(34).profileId);assert.notEqual(profile(43).profileId,profile(49).profileId);});

test('HINK-E0583A51 is native 648x480 monochrome across firmware, catalogProfile and processor',()=>{
  const p=profile(61);assert(p);
  assert.deepEqual([p.width,p.height,p.family,p.profileId],[648,480,'bw','mono-v1']);
  assert.deepEqual(p.inks,['black','white']);
  const catalogProfile=JSON.parse(fs.readFileSync('config/panel_profiles.json','utf8')).find(s=>s.panel===61);
  assert.deepEqual(catalogProfile,statuses.find(s=>s.panel===61));
  assert.equal(profile(1).family,'bwr');assert.equal(profile(10).family,'bwr');
  assert.deepEqual([profile(30).width,profile(30).height],[600,448]);
  const out=P.processProfile(image(648,480),p,{mode:'mono'});
  for(let i=0;i<out.data.length;i+=4){assert([0,255].includes(out.data[i]));assert.equal(out.data[i],out.data[i+1]);assert.equal(out.data[i],out.data[i+2]);}
});

test('EL057TD1 is native 600x448 BW across firmware, catalogProfile and image processing',()=>{
  const p=profile(62);assert(p);
  assert.deepEqual([p.width,p.height,p.family,p.profileId],[600,448,'bw','mono-v1']);
  assert.deepEqual(p.inks,['black','white']);
  const catalogProfile=JSON.parse(fs.readFileSync('config/panel_profiles.json','utf8')).find(s=>s.panel===62);
  assert.deepEqual(catalogProfile,statuses.find(s=>s.panel===62));
  const out=P.processProfile(image(600,448),p,{mode:'mono'});
  for(let i=0;i<out.data.length;i+=4){
    assert([0,255].includes(out.data[i]));
    assert.equal(out.data[i],out.data[i+1]);assert.equal(out.data[i],out.data[i+2]);
    assert.equal(out.data[i+3],255);
  }
  const endpoints=image(600,448);
  for(let i=0;i<600*448;++i)endpoints.data.set(i%2?[255,255,255,255]:[0,0,0,255],i*4);
  const before=hash(endpoints.data);P.processProfile(endpoints,p,{mode:'mono'});
  assert.equal(hash(endpoints.data),before);
});

test('EL057TD1 does not change ID56 BWR or ID57 BWY identities',()=>{
  const legacy=JSON.parse(fs.readFileSync('test/epd/fixtures/panel-ids-2.3.8.json','utf8')).profiles;
  const catalogProfile=JSON.parse(fs.readFileSync('config/panel_profiles.json','utf8'));
  for(const [id,family,inks] of [[56,'bwr',['black','white','red']],[57,'bwy',['black','white','yellow']]]){
    const status=statuses.find(s=>s.panel===id),frozen=legacy.find(s=>s.panel===id),p=profile(id);
    assert.deepEqual(status,frozen);assert.deepEqual(catalogProfile.find(s=>s.panel===id),frozen);
    assert.deepEqual([p.width,p.height,p.family],[600,448,family]);assert.deepEqual(p.inks,inks);
    const palette=P.profilePalette(p),im=image(600,448),allowed=palette.map(c=>c.join(','));
    P.processProfile(im,p,{mode:'color'});
    for(let i=0;i<im.data.length;i+=4)assert(allowed.includes([...im.data.subarray(i,i+3)].join(','))&&im.data[i+3]===255);
  }
});

test('FPC-C001 candidate has native 800x480 BWR and three legal inks',()=>{
  const p=profile(63);assert(p);
  assert.deepEqual([p.width,p.height,p.family,p.profileId],[800,480,'bwr','coverage-three-v1']);
  assert.deepEqual(p.inks,['black','white','red']);
  const catalogProfile=JSON.parse(fs.readFileSync('config/panel_profiles.json','utf8')).find(s=>s.panel===63);
  assert.deepEqual(catalogProfile,statuses.find(s=>s.panel===63));
  assert.equal(catalogProfile.panel_has_red,true);assert.equal(catalogProfile.panel_has_yellow,false);
  const palette=P.profilePalette(p),allowed=palette.map(c=>c.join(',')),im=image(800,480);
  P.processProfile(im,p,{mode:'color'});
  for(let i=0;i<im.data.length;i+=4)assert(allowed.includes([...im.data.subarray(i,i+3)].join(','))&&im.data[i+3]===255);
  const endpoints=image(800,480);
  for(let i=0;i<800*480;++i)endpoints.data.set([...palette[i%3],255],i*4);
  const before=hash(endpoints.data);P.processProfile(endpoints,p,{mode:'color'});
  assert.equal(hash(endpoints.data),before);
});

test('FPC-C001 candidate leaves ID29 GDEY075Z08 profile unchanged',()=>{
  const legacy=JSON.parse(fs.readFileSync('test/epd/fixtures/panel-ids-2.3.8.json','utf8')).profiles.find(s=>s.panel===29);
  const catalogProfile=JSON.parse(fs.readFileSync('config/panel_profiles.json','utf8')).find(s=>s.panel===29);
  assert.deepEqual(statuses.find(s=>s.panel===29),legacy);assert.deepEqual(catalogProfile,legacy);
  const p=profile(29);assert.deepEqual([p.width,p.height,p.family,p.profileId],[800,480,'bwr','coverage-three-v1']);
  assert.deepEqual(p.inks,['black','white','red']);
});

test('Miaoyue GDEY0426T82 has native 800x480 BW firmware/catalogProfile/processor profiles',()=>{
  const p=profile(64);assert(p);
  assert.deepEqual([p.width,p.height,p.family,p.profileId],[800,480,'bw','mono-v1']);
  assert.deepEqual(p.inks,['black','white']);
  const catalogProfile=JSON.parse(fs.readFileSync('config/panel_profiles.json','utf8')).find(s=>s.panel===64);
  assert.deepEqual(catalogProfile,statuses.find(s=>s.panel===64));
  assert.equal(catalogProfile.panel_has_red,false);assert.equal(catalogProfile.panel_has_yellow,false);
  const im=image(800,480);P.processProfile(im,p,{mode:'mono'});
  for(let i=0;i<im.data.length;i+=4){
    assert([0,255].includes(im.data[i]));assert.equal(im.data[i],im.data[i+1]);
    assert.equal(im.data[i],im.data[i+2]);assert.equal(im.data[i+3],255);
  }
  const endpoints=image(800,480);
  for(let i=0;i<800*480;++i)endpoints.data.set(i%2?[255,255,255,255]:[0,0,0,255],i*4);
  const before=hash(endpoints.data);P.processProfile(endpoints,p,{mode:'mono'});
  assert.equal(hash(endpoints.data),before);
});

test('Miaoyue SSD1677 port preserves the independent ID8 P426010 identity',()=>{
  const legacy=JSON.parse(fs.readFileSync('test/epd/fixtures/panel-ids-2.3.8.json','utf8')).profiles.find(s=>s.panel===8);
  const catalogProfile=JSON.parse(fs.readFileSync('config/panel_profiles.json','utf8')).find(s=>s.panel===8);
  assert.deepEqual(statuses.find(s=>s.panel===8),legacy);assert.deepEqual(catalogProfile,legacy);
  assert.notEqual(catalogProfile.panel_name,statuses.find(s=>s.panel===64).panel_name);
  const p=profile(8);assert.deepEqual([p.width,p.height,p.family,p.profileId],[800,480,'bw','mono-v1']);
  assert.deepEqual(p.inks,['black','white']);
});

test('HINK-E075A07-A0 reuses ID33 at native 880x528 with three legal inks',()=>{
  const p=profile(33);assert(p);assert.deepEqual([p.width,p.height,p.family,p.profileId],[880,528,'bwr','coverage-three-v1']);
  assert.deepEqual(p.inks,['black','white','red']);
  const catalogProfile=JSON.parse(fs.readFileSync('config/panel_profiles.json','utf8')).find(s=>s.panel===33);
  assert.deepEqual(catalogProfile,statuses.find(s=>s.panel===33));assert(catalogProfile.panel_name.includes('HINK-E075A07-A0'));
  const palette=P.profilePalette(p),im=image(880,528);
  for(let i=0;i<880*528;++i)im.data.set([...palette[i%3],255],i*4);
  const before=hash(im.data);P.processProfile(im,p,{mode:'color'});assert.equal(hash(im.data),before);
});

test('WF0750 BWR exposes red without changing the saved BW profile',()=>{
  const p=profile(60);assert(p);assert.deepEqual([p.width,p.height,p.family,p.profileId],[640,384,'bwr','coverage-three-v1']);
  assert.deepEqual(p.inks,['black','white','red']);assert.equal(profile(59).family,'bw');
  const catalogProfile=JSON.parse(fs.readFileSync('config/panel_profiles.json','utf8')).find(s=>s.panel===60);
  assert.deepEqual(catalogProfile,statuses.find(s=>s.panel===60));
  const palette=P.profilePalette(p),im=image(640,384);
  for(let i=0;i<640*384;++i)im.data.set([...palette[i%3],255],i*4);
  const before=hash(im.data);P.processProfile(im,p,{mode:'color'});assert.equal(hash(im.data),before);
});

test('WF0750T8 reference uses native 640x384 monochrome throughout the inventory',()=>{
  const p=profile(59);assert(p);assert.deepEqual([p.width,p.height,p.family,p.profileId],[640,384,'bw','mono-v1']);
  assert.deepEqual(p.inks,['black','white']);
  const catalogProfile=JSON.parse(fs.readFileSync('config/panel_profiles.json','utf8')).find(s=>s.panel===59);
  assert.deepEqual(catalogProfile,statuses.find(s=>s.panel===59));
  const out=P.processProfile(image(640,384),p,{mode:'mono'});
  for(let i=0;i<out.data.length;i+=4){assert([0,255].includes(out.data[i]));assert.equal(out.data[i],out.data[i+1]);assert.equal(out.data[i],out.data[i+2]);}
});

test('AC057TC1 has an isolated 600x448 seven-color profile without AC073 calibration',()=>{
  const p=profile(58);assert(p);assert.equal(p.profileId,'ac057tc1-7c-v1');
  assert.deepEqual([p.width,p.height,p.family],[600,448,'e7']);assert.equal(p.inks.length,7);
  const status=statuses.find(s=>s.panel===58);
  assert.equal(P.profileFromStatus({...status,panel_width:800}),null);
  assert.equal(P.profileFromStatus({...status,image_profile:{...status.image_profile,id:'ac073tc1-7c-v1'}}),null);
  const tuned=P.profileTuning(p,{el073Algorithm:'ac073-spec-fs',blueBoost:80},'color');
  assert.equal(tuned.el073Algorithm,'q4');assert.equal(tuned.blueBoost,0);assert.equal(P.appearancePalette(p,tuned),null);
  assert.equal(P.el073Preset(p,'natural').el073Algorithm,'q4');
  const palette=P.profilePalette(p),im=image(600,448);
  for(let i=0;i<600*448;i++)im.data.set([...palette[i%7],255],i*4);
  const before=hash(im.data);P.processProfile(im,p,{mode:'color'});assert.equal(hash(im.data),before);
});
test('EL057TR1 reference preserves the existing three-color contract',()=>{
  const p=profile(56);assert(p);assert.equal(p.width,600);assert.equal(p.height,448);
  assert.equal(p.family,'bwr');assert.equal(p.profileId,'coverage-three-v1');
  assert.deepEqual(p.inks,['black','white','red']);
  const out=P.processProfile(image(600,448),p),allowed=P.profilePalette(p).map(c=>c.join(','));
  for(let i=0;i<out.data.length;i+=4)assert(allowed.includes([...out.data.subarray(i,i+3)].join(','))&&out.data[i+3]===255);
});
test('missing and contradictory capabilities are rejected',()=>{
  for(const s of [null,{}, {...statuses[0],image_profile:null},{...statuses[0],panel_width:0},{...statuses[0],panel_width:8000000},{...statuses.find(s=>s.panel===43),panel:0},{...statuses[0],image_profile:{id:'coverage-three-v1',color_type:'bwr',inks:['black','white','yellow']}}])assert.equal(P.profileFromStatus(s),null);
});
for(const id of [47,50,19,20,10,34,37,44,51,52,53,43,49,54,55,65,66,67,68])test('panel '+id+' native processing uses legal inks',()=>{
  const p=profile(id),mode=p.family==='bw'?'mono':'color',im=image(p.width,p.height);
  P.processProfile(im,p,{mode});const allowed=P.profilePalette(p).map(c=>c.join(','));for(let i=0;i<im.data.length;i+=4)assert.ok(allowed.includes([...im.data.slice(i,i+3)].join(','))&&im.data[i+3]===255);
});
for(const id of [19,34,37,44,51,52,53])test('panel '+id+' neutral ramp stays BW',()=>{const p=profile(id),im=image(p.width,p.height,true);P.processProfile(im,p,{mode:'color'});for(let i=0;i<im.data.length;i+=4){assert.ok([0,255].includes(im.data[i]));assert.equal(im.data[i],im.data[i+1]);assert.equal(im.data[i],im.data[i+2]);}});
test('all four-color panels default to hybrid while previous matcher remains available',()=>{
  for(const s of statuses.filter(s=>s.image_profile.color_type==='bwry'))assert.equal(P.profileDefaults(profile(s.panel),'color').dotPattern,'hybrid');
  for(const id of [34,37]){const p=profile(id),im=image(p.width,p.height),a=P.processProfile({...im,data:im.data.slice()},p,{mode:'color'}),b=P.process({...im,data:im.data.slice()},{...P.defaults('color'),neutralProtection:id===34?35:0,dotPattern:'hybrid',mode:'color'});assert.equal(hash(a.data),hash(b.data));}
  assert.equal(P.profileDefaults(profile(34),'color').neutralProtection,35);
  assert.equal(P.profileDefaults(profile(44),'color').neutralProtection,0);
  assert.equal(P.profileDefaults(profile(52),'color').grainSuppression,70);
  assert.equal(P.profileDefaults(profile(51),'color').grainSuppression,0);
  assert.equal(P.profileDefaults(profile(53),'color').grainSuppression,0);
  assert.equal(P.profileDefaults(profile(19),'color').dotPattern,'regular');
});
test('E6 core matches frozen algorithm with neutral and tuned values',()=>{for(const id of [43,49]){const p=profile(id),im=image(p.width,p.height);for(const tune of [{},{brightness:7,contrast:112,gamma:90,sharp:15,dither:70}]){const params={...P.defaults('color'),...tune};const a=P.processProfile({...im,data:im.data.slice()},p,{...params,mode:'color'}),b=scope.self.LegacyProcessor.process({...im,data:im.data.slice()},p,params);assert.equal(hash(a.data),hash(b.data));}}});
test('profile worker preserves identity and matches fallback',()=>{
  let response;const context={self:{postMessage:r=>response=r}};vm.runInNewContext(fs.readFileSync('web/image_processor.js','utf8'),context);
  const p=profile(37),im=image(p.width,p.height),job={epoch:12,revision:7,panel:37,profileId:p.profileId,profile:p,width:p.width,height:p.height,params:P.profileDefaults(p,'color'),mode:'color',buffer:im.data.slice().buffer};
  context.self.onmessage({data:job});assert.equal(response.panel,37);assert.equal(response.profileId,p.profileId);assert.equal(hash(new Uint8ClampedArray(response.buffer)),hash(P.processProfile(im,p,{mode:'color'}).data));
  context.self.onmessage({data:{...job,buffer:new ArrayBuffer(1)}});assert.ok(response.error);assert.equal(response.revision,7);
});
test('text threshold and pure endpoints remain exact across capabilities',()=>{for(const id of [47,50,10,34,37,44,51,52,53,43,49]){const p=profile(id),im=image(p.width,p.height,true);P.processProfile(im,p,{mode:'text',sharp:100,dither:160,shadows:100});for(let y=0;y<p.height;y++)for(let x=0;x<p.width;x++)assert.equal(im.data[(y*p.width+x)*4],Math.round(x*255/(p.width-1))<128?0:255);}});
test('legacy P730010 compatibility preserves ID54 pixels and algorithm controls',()=>{
  const a=profile(54),b=P.profileFromStatus({...statuses.find(s=>s.panel===55),image_profile:{id:'e6-p730010-compat-v1',color_type:'e6',inks:a.inks}}),im=image(800,480);
  assert.notEqual(a.profileId,b.profileId);
  for(const name of ['natural','vivid','soft','detail']){
    assert.deepEqual(P.el073Preset(a,name),P.el073Preset(b,name));
    const params={...P.el073Preset(b,name),mode:'color'};
    assert.equal(hash(P.processProfile({...im,data:im.data.slice()},a,params).data),hash(P.processProfile({...im,data:im.data.slice()},b,params).data));
  }
  assert(P.needsDitherWorker(b,{el073Algorithm:'opendisplay-fs'},'color'));
});
async function checkPhotoMarkers(){
  const png=fs.readFileSync('test/web/fixtures/reference.png');
  const original=new Blob([png],{type:'image/png'});
  const tags={2:'0202d93ab071',3:'0203ae3d80e7',4:'01016b1eb208',5:'0102f217e3b2'};
  for(const {p,mode,kind} of boardPhotos){
    const marked=P.markPhotoPng(original,p,mode);
    if(kind===1){assert.strictEqual(marked,original);continue;}
    const actual=Buffer.from(await marked.arrayBuffer());
    const chunk=Buffer.from('000000026d735047'+tags[kind],'hex');
    assert.deepEqual(actual,Buffer.concat([png.subarray(0,33),chunk,png.subarray(33)]));
  }
  assert.strictEqual(P.markPhotoPng(original,profile(37),'color'),original);
  assert.throws(()=>P.markPhotoPng(original,profile(37),'gray4'));
}
checkPhotoMarkers().then(()=>{
  console.log('PASS shared PNG markers preserve ordinary images and use the native msPG payload and CRC');
  console.log(`${count+1} panel profile tests passed`);
}).catch(error=>{console.error(error);process.exitCode=1;});
