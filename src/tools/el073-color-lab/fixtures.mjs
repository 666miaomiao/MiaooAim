import {NATIVE,NAMES} from './core.mjs';
export function fixtures(width=800,height=480){
  const image=(name,fn)=>{
    const data=new Uint8ClampedArray(width*height*4);
    for(let y=0;y<height;y++)for(let x=0;x<width;x++)data.set([...fn(x,y),255],(y*width+x)*4);
    return {name,width,height,data};
  };
  const native=image('native-inks',(x,y)=>NATIVE[NAMES[Math.min(5,Math.floor(y*6/height))]]);
  const samples=[[34,134,150],[210,95,15],[234,177,124],[238,209,169],[128,128,128],[220,220,220],
    [60,12,14],[180,45,80],[200,170,125],[55,90,125],[70,120,95],[245,235,218]];
  const patches=image('mixed-patches',(x,y)=>samples[Math.min(11,Math.floor(y*3/height)*4+Math.floor(x*4/width))]);
  const ramps=image('ramps',(x,y)=>{
    const t=x/(width-1),band=Math.min(3,Math.floor(y*4/height));
    if(band===0)return Array(3).fill(Math.round(t*255));
    const starts=[[0,0,0],[0,0,0],[10,35,65],[50,10,10]],ends=[[255,255,255],[255,220,170],[80,195,190],[240,100,75]];
    return starts[band].map((v,k)=>Math.round(v+(ends[band][k]-v)*t));
  });
  const lines=image('fine-lines',(x,y)=>{
    if(x===0||y===0||x===width-1||y===height-1||x%31===0||y%29===0)return NATIVE.black;
    return NATIVE[NAMES[(Math.floor(x/80)+Math.floor(y/60))%6]];
  });
  const aa=image('antialiased-lines',(x,y)=>{
    const vertical=Math.abs((x%41)-20),horizontal=Math.abs((y%37)-18);
    const diagonal=Math.abs((x+y)%53-26);
    const coverage=Math.min(1,Math.min(vertical,horizontal,diagonal)/1.7);
    const bg=samples[Math.floor(y*3/height)%3];
    return bg.map(v=>Math.round(12+(v-12)*coverage));
  });
  return [native,patches,ramps,lines,aa];
}
