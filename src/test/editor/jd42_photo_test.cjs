const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const crypto=require('node:crypto');
const P=require('../../web/image_processor.js');
const root=path.resolve(__dirname,'../..');
const profile=P.profileFromStatus({panel:37,panel_width:400,panel_height:300,
  image_profile:{id:'jd79668-v1',color_type:'bwry',inks:['black','white','red','yellow']}});
const hash=data=>crypto.createHash('sha256').update(data).digest('hex');
const solid=(color,w=400,h=300)=>{const data=new Uint8ClampedArray(w*h*4);for(let i=0;i<data.length;i+=4)data.set([...color,255],i);return {width:w,height:h,data};};
const copy=image=>({...image,data:image.data.slice()});
const countInk=(image,color)=>{let n=0;for(let i=0;i<image.data.length;i+=4)if(color.every((c,k)=>image.data[i+k]===c))n++;return n;};
function period8(image){
  // Power at all seven horizontal/vertical harmonics of an 8-pixel repeat,
  // measured on the central 256x256 region to avoid the diffusion boundary.
  const size=256,ox=72,oy=22;let sum=0,sum2=0;const rows=new Float64Array(size),cols=new Float64Array(size);
  for(let y=0;y<size;y++)for(let x=0;x<size;x++){
    const i=((y+oy)*image.width+x+ox)*4;
    const v=(.2126*image.data[i]+.7152*image.data[i+1]+.0722*image.data[i+2])/255;
    rows[y]+=v;cols[x]+=v;sum+=v;sum2+=v*v;
  }
  const mean=sum/(size*size),variance=sum2/(size*size)-mean*mean;
  if(variance<1e-12)return 0;
  let power=0;
  for(const axis of [rows,cols])for(let harmonic=1;harmonic<=7;harmonic++){
    let re=0,im=0;for(let n=0;n<size;n++){const angle=2*Math.PI*harmonic*n/8;const v=axis[n]/size-mean;re+=v*Math.cos(angle);im+=v*Math.sin(angle);}
    power+=(re*re+im*im)/(size*size*variance);
  }
  return power;
}
function run(){
  assert.equal(typeof P.processGeneratedPhoto,'function','generated-photo entry must exist without changing generic defaults');
  assert.equal(P.generatedPhotoPreset(profile),'jd42-photo-v2');
  const palette=P.profilePalette(profile);
  const allowed=new Set(palette.map(c=>c.join(',')));
  const densities=[];
  for(const level of [16,24,32,48,64]){
    const image=P.processGeneratedPhoto(solid([level,level,level]),profile);
    const white=countInk(image,[255,255,255]);densities.push({level,white});
    for(let i=0;i<image.data.length;i+=4){assert.equal(image.data[i],image.data[i+1]);assert.equal(image.data[i],image.data[i+2]);assert.equal(image.data[i+3],255);}
    assert(white>0&&white<120000,'dark gray must retain tonal dots');
  }
  for(let i=1;i<densities.length;i++)assert(densities[i].white>densities[i-1].white,'dark gray density must be strictly increasing');
  for(const color of [...palette,[255,0,0],[255,255,0]]){
    const image=P.processGeneratedPhoto(solid(color),profile),expected=color[0]===255&&color[1]===0?palette[2]:color[0]===255&&color[1]===255&&color[2]===0?palette[3]:color;
    assert.equal(countInk(image,expected),120000,'pure ink endpoints must remain exact');
  }
  const patterns=[[32,32,32],[64,64,64],[96,96,96],[128,128,128],[160,160,160],[192,192,192],[120,116,110],[160,154,144]];
  const peaks=patterns.map(color=>{
    const source=solid(color),old=P.processProfile(copy(source),profile),next=P.processGeneratedPhoto(copy(source),profile);
    for(let i=0;i<next.data.length;i+=4)assert(allowed.has([...next.data.subarray(i,i+3)].join(',')));
    const oldWarm=countInk(old,palette[2])+countInk(old,palette[3]),newWarm=countInk(next,palette[2])+countInk(next,palette[3]);
    assert(newWarm<=oldWarm,'low-chroma patches must not gain warm ink');
    return {color,old:period8(old),next:period8(next)};
  });
  const oldMean=peaks.reduce((s,v)=>s+v.old,0)/peaks.length,nextMean=peaks.reduce((s,v)=>s+v.next,0)/peaks.length;
  assert(oldMean>0&&nextMean<=oldMean*.7,'mean 8px periodic power must fall by at least 30%');
  const endpoints=solid([255,255,255]);
  for(let y=0;y<300;y++)for(let x=0;x<400;x++)if(x===0||y===0||x===399||y===299||(x>=40&&x<160&&y>=40&&y<160&&(((x-40)>>2)^((y-40)>>2))%2))endpoints.data.set([0,0,0,255],(y*400+x)*4);
  assert.equal(hash(P.processGeneratedPhoto(copy(endpoints),profile).data),hash(endpoints.data),'binary borders and fine modules must not change');
  assert.equal(P.generatedPhotoPreset({...profile,id:34,profileId:'jd79665-v1'}),null);
  assert.throws(()=>P.processProfile(solid([128,128,128]),profile,{generatedPreset:'unknown'}));
  const baselines=JSON.parse(fs.readFileSync(path.join(__dirname,'fixtures/jd42_photo_baseline.json'),'utf8'));
  const statuses=JSON.parse(fs.readFileSync(path.join(root,'config/panel_profiles.json'),'utf8'));
  for(const baseline of baselines){
    const p=P.profileFromStatus(statuses.find(s=>s.panel===baseline.id));assert(p);
    const image=solid([0,0,0],p.width,p.height);
    for(let y=0;y<p.height;y++)for(let x=0;x<p.width;x++){const i=(y*p.width+x)*4;image.data[i]=(x*7+y*3)%256;image.data[i+1]=(x*2+y*11)%256;image.data[i+2]=(x*13+y*5)%256;}
    assert.equal(hash(P.processProfile(copy(image),p).data),baseline.hash,'generic profile changed: '+p.id);
    if(p.id!==37)assert.equal(hash(P.processGeneratedPhoto(copy(image),p).data),baseline.hash,'non-ID37 generated path changed: '+p.id);
  }
  const summary={preset:'jd42-photo-v2',parameters:P.generatedPhotoTuning(profile),densities,periodicPower:{oldMean,nextMean,reduction:1-nextMean/oldMean},peaks,unchangedGenericProfiles:baselines.length};
  console.log('PASS ID37 generated-photo quality gates '+JSON.stringify(summary));
  return summary;
}
if(require.main===module)run();
module.exports={run,profile,solid,copy,period8,hash};
