const assert = require('node:assert/strict');
const P = require('../../web/image_processor.js');

const profile = P.profileFromStatus({panel:37, panel_width:400, panel_height:300,
  image_profile:{id:'jd79668-v1',color_type:'bwry',inks:['black','white','red','yellow']}});
function render(pixel, params={}) {
  const data = new Uint8ClampedArray(400*300*4);
  for (let y=0; y<300; y++) for (let x=0; x<400; x++) data.set(pixel(x,y),4*(y*400+x));
  return P.processProfile({data,width:400,height:300},profile,{mode:'mono',...params}).data;
}
const levels = [0,12,28,64,128,192,238,249,255];
const ramp = (x,y) => {
  const v=levels[Math.floor(y/32)%levels.length];
  return [v,v,v,255];
};
const result=render(ramp);
assert.deepEqual(result,render(ramp,{dotPattern:'fine'}));
assert.equal(P.profileTuning(profile,{dotPattern:'fine'},'mono').dotPattern,'fine');
assert.notEqual(P.profileTuning({...profile,id:34},{dotPattern:'fine'},'mono').dotPattern,'fine');
assert.notEqual(P.profileTuning(profile,{dotPattern:'fine'},'color').dotPattern,'fine');
for (let band=0; band<levels.length; band++){
  let white=0;
  for(let y=band*32; y<(band+1)*32; y++) for(let x=0; x<400; x++){
    const i=(y*400+x)*4, v=result[i];
    assert((v===0||v===255)&&v===result[i+1]&&v===result[i+2]&&result[i+3]===255);
    white+=v/255;
  }
  assert(Math.abs(white/(400*32)-levels[band]/255)<.01,'white coverage for '+levels[band]);
}
const binary=(x,y)=>(x%7===0 || y===51) ? [0,0,0,255] : [128,12,70,0];
const lines=render(binary);
for(let y=0;y<300;y++)for(let x=0;x<400;x++){
  const i=(y*400+x)*4;
  assert.equal(lines[i],binary(x,y)[3]===255?0:255);
}
const thresholded=render(ramp,{dither:0});
assert.notDeepEqual(result,thresholded);
assert.equal(thresholded[(400*70)*4],0);
assert.equal(thresholded[(400*196)*4],255);
console.log('ID37 fine monochrome: tone coverage, deterministic pixels, one-pixel lines, transparency, controls and profile isolation passed');

// The diagnostic frame format remains available to offline tools.
const bars=new Uint8ClampedArray(400*300*4);
for(let y=0;y<300;y++)for(let x=0;x<400;x++){
  const value=255-85*Math.floor(x/100);
  bars.set([value,value,value,255],4*(y*400+x));
}
const prepared=P.processProfile({width:400,height:300,data:bars},profile,{mode:'gray4'});
const packed=P.jd37GrayBytes(prepared);
assert.equal(packed.length,30000);
assert(packed.every((byte,i)=>byte===[255,170,85,0][Math.floor((i%100)/25)]));
