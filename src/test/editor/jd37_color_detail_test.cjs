const assert=require('node:assert/strict');
const P=require('../../web/image_processor.js');
const {profile,solid,copy}=require('./jd42_photo_test.cjs');
const palette=P.profilePalette(profile),textColor=[32,30,24];
const base=solid([188,51,45]);
function paint(x,y,color){base.data.set([...color,255],(y*400+x)*4);}
for(let y=0;y<300;y++)for(let x=0;x<400;x++){
  if(y<40)paint(x,y,palette[x>>7]);
  else if(y<100)paint(x,y,[221,167,28]);
  else if(y>=200)paint(x,y,[100,100,100]);
  if(y>=52&&y<92&&x%7===0)paint(x,y,textColor);
}
function run(pattern,grainSuppression=65){
  return P.processProfile(copy(base),profile,{mode:'color',dotPattern:pattern,grainSuppression}).data;
}
const before=run('hybrid'),after=run('detail4');
assert.deepEqual(run('detail4'),after);
assert.notDeepEqual(run('detail4',0),after);
assert.equal(P.algorithmRevision(profile,{dotPattern:'detail4'},'color'),'jd37-detail-color-v1');
assert.equal(P.profileTuning(profile,{dotPattern:'detail4'},'color').dotPattern,'detail4');
assert.notEqual(P.profileTuning({...profile,id:34},{dotPattern:'detail4'},'color').dotPattern,'detail4');
const allowed=new Set(palette.map(c=>c.join(',')));
let oldRedNoise=0,newRedNoise=0,darkLines=0,totalLines=0;
for(let y=0;y<300;y++)for(let x=0;x<400;x++){
  const i=(y*400+x)*4,[r,g,b]=after.subarray(i,i+3);
  assert(allowed.has([r,g,b].join(','))&&after[i+3]===255);
  if(y<40)assert.deepEqual([...after.subarray(i,i+3)],palette[x>>7]);
  if(y>=108&&y<192){
    oldRedNoise+=Number(before[i]!==palette[2][0]);
    newRedNoise+=Number(r!==palette[2][0]);
  }
  if(y>=54&&y<90&&x%7===0){totalLines++;darkLines+=Number(r===0);}
  if(y>=206)assert(r===g&&g===b,'a neutral field acquired warm ink');
}
assert(newRedNoise<oldRedNoise*.5,'near-red field must retain the dominant ink');
assert(darkLines/totalLines>.9,'fine dark strokes must stay distinct on yellow');
console.log({oldRedNoise,newRedNoise,darkLines,totalLines});

// Equal per-ink counts over a full rank tile; measure four-connected dots in
// flat colors so intended strokes and edges cannot inflate the grain score.
const tones=[[65,65,65],[109,109,109],[218,163,47],[224,125,74],[215,166,136],[157,120,76]];
let joinedOld=0,joinedNew=0,fields=0;
for(const tone of tones){
  const scores=[];
  for(const dotPattern of ['detail4','micro4']){
    const rgba=P.processProfile(solid(tone),profile,{mode:'color',dotPattern,grainSuppression:65}).data;
    const counts=new Map(),joined=new Map();
    for(let y=64;y<128;y++)for(let x=64;x<128;x++){
      const i=(y*400+x)*4,k=rgba[i];
      counts.set(k,(counts.get(k)||0)+1);
      if([i-4,i+4,i-1600,i+1600].some(j=>rgba[j]===k))joined.set(k,(joined.get(k)||0)+1);
    }
    scores.push({counts,joined});
  }
  assert.deepEqual(scores[0].counts,scores[1].counts);
  for(const [k,n] of scores[0].counts)if(n>4096*.02&&n<4096*.45){
    joinedOld+=(scores[0].joined.get(k)||0)/n;joinedNew+=(scores[1].joined.get(k)||0)/n;fields++;
  }
}
assert(fields>0&&joinedNew<joinedOld*.65,'fewer four-connected minority dots at identical ink coverage');
for(const name of ['natural','portrait','landscape','illustration','chart','scan']){
  const preset=P.jd37ScenePreset(profile,name);
  assert.equal(P.jd37SceneName(profile,preset),name);
  assert.equal(P.jd37SceneName(profile,{...preset,brightness:7}),'custom');
}
assert.throws(()=>P.jd37ScenePreset({...profile,id:34},'natural'));

const paper=solid([255,255,255]);
for(let y=0;y<300;y++)for(let x=0;x<400;x++){
  const background=90+Math.round(x*.35),level=y%20===10?Math.round(background*.4):background;
  paper.data.set(y>=250&&x>=320?[192,57,43,255]:[level,level,level,255],(y*400+x)*4);
}
const scan=P.processProfile(paper,profile,{...P.jd37ScenePreset(profile,'scan'),mode:'color'}).data;
for(const x of [40,150,300]){
  assert.equal(scan[(54*400+x)*4],255,'shaded paper should remain white');
  assert.equal(scan[(70*400+x)*4],0,'a dark stroke on shaded paper must survive');
}
assert.deepEqual([...scan.subarray((270*400+350)*4,(270*400+350)*4+4)],[192,57,43,255]);
