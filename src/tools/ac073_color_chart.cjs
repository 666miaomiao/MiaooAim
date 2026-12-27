// Exact native inks and integer bitmap lettering: no antialiasing or dithering.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const sharp=require('sharp');
const P=require('../web/image_processor.js');
const glyphs={
  A:[14,17,17,31,17,17,17],B:[30,17,17,30,17,17,30],C:[14,17,16,16,16,17,14],
  D:[30,17,17,17,17,17,30],E:[31,16,16,30,16,16,31],G:[14,17,16,23,17,17,14],
  H:[17,17,17,31,17,17,17],I:[31,4,4,4,4,4,31],K:[17,18,20,24,20,18,17],
  L:[16,16,16,16,16,16,31],N:[17,25,25,21,19,19,17],O:[14,17,17,17,17,17,14],
  R:[30,17,17,30,20,18,17],T:[31,4,4,4,4,4,4],U:[17,17,17,17,17,17,14],
  V:[17,17,17,17,17,10,4],W:[17,17,17,21,21,21,10],Y:[17,17,10,4,4,4,4],
  0:[14,17,19,21,25,17,14],1:[4,12,4,4,4,4,14],2:[14,17,1,2,4,8,31],
  3:[30,1,1,14,1,1,30],4:[2,6,10,18,31,2,2],5:[31,16,16,30,1,1,30],
  6:[14,16,16,30,17,17,14],7:[31,1,2,4,8,8,8]
};
const width=800,height=480,data=Buffer.alloc(width*height*3,255);
const inks=[['BLACK',0,[0,0,0]],['WHITE',1,[255,255,255]],['GREEN',2,[0,255,0]],
  ['BLUE',3,[0,0,255]],['RED',4,[255,0,0]],['YELLOW',5,[255,255,0]],['ORANGE',6,[255,128,0]]];
function rect(x,y,w,h,rgb){
  assert(x>=0&&y>=0&&x+w<=width&&y+h<=height);
  for(let yy=y;yy<y+h;yy++)for(let xx=x;xx<x+w;xx++)data.set(rgb,(yy*width+xx)*3);
}
function text(value,x,y,scale,rgb){
  for(const ch of value){
    if(ch!==' '){
      assert(glyphs[ch],'Missing glyph '+ch);
      glyphs[ch].forEach((row,yy)=>{for(let xx=0;xx<5;xx++)if(row&(16>>xx))rect(x+xx*scale,y+yy*scale,scale,scale,rgb);});
    }
    x+=6*scale;
  }
}
text('AC073TC1   ID55',14,8,2,[0,0,0]);
inks.forEach(([name,code,rgb],i)=>{
  const y=32+i*60;
  rect(12,y,776,60,[0,0,0]);rect(13,y+1,774,58,rgb);
  text(name+'  '+code,32,y+16,4,[0,3,4].includes(code)?[255,255,255]:[0,0,0]);
});
text('NATIVE RGB',14,460,2,[0,0,0]);
(async()=>{
  const directory=path.resolve('output/ac073-diagnostic');fs.mkdirSync(directory,{recursive:true});
  const file=path.join(directory,'AC073TC1-ID55-seven-native-inks-800x480.png');
  const png=await sharp(data,{raw:{width,height,channels:3}}).png({palette:true,colors:7,dither:0}).toBuffer();
  const decoded=await sharp(png).removeAlpha().raw().toBuffer();assert.deepEqual(decoded,data);
  const rgba=await sharp(png).ensureAlpha().raw().toBuffer();
  const profile={id:55,width,height,family:'e7',profileId:'ac073tc1-7c-v1',inks:['black','white','red','yellow','blue','green','orange']};
  const processed=P.processProfile({width,height,data:new Uint8ClampedArray(rgba)},profile);
  assert.deepEqual(Buffer.from(processed.data),rgba);
  fs.writeFileSync(file,png);
  console.log('Verified: seven exact native inks, PNG lossless roundtrip and ID55 natural upload pixel parity.\n'+file);
})().catch(e=>{console.error(e);process.exitCode=1;});
