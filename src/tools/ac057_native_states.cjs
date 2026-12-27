// Deterministic native-ink fixtures. No device access or analog parameter changes.
const assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path');
const {crc32}=require('node:zlib'),{createHash}=require('node:crypto');
const sharp=require('sharp');
const P=require('../web/image_processor.js');
require('../web/opendisplay_dither.js');

(async()=>{
  const width=600,height=448,bytes=134400,out=path.resolve('output/ac057-native-states');
  fs.mkdirSync(out,{recursive:true});
  const profile={id:58,width,height,family:'e7',profileId:'ac057tc1-7c-v1',inks:['black','white','red','yellow','blue','green','orange']};
  const report={width,height,frameBytes:bytes,note:'CRC covers the software 4bpp frame, not an electrical or panel-RAM readback',states:[]};
  for(const [name,code,rgb,expected] of [
    ['black',0,[0,0,0],'6f0374a9'],['white',1,[255,255,255],'2fa3b7c8'],['blue',3,[0,0,255],'aee2310a']
  ]){
    const raw=Buffer.alloc(width*height*4,Buffer.from([...rgb,255]));
    for(const el073Algorithm of ['q4','ac057-spec-fs','ac057-spec-atkinson']){
      const im=P.processProfile({width,height,data:new Uint8ClampedArray(raw)},profile,{el073Algorithm});
      assert.deepEqual(Buffer.from(im.data),raw,'native fixture survives '+el073Algorithm);
    }
    const png=await sharp(raw,{raw:{width,height,channels:4}}).png({compressionLevel:9}).toBuffer();
    const decoded=await sharp(png).ensureAlpha().raw().toBuffer({resolveWithObject:true});
    assert.equal(decoded.info.width,width);assert.equal(decoded.info.height,height);assert.deepEqual(decoded.data,raw);
    const wire=Buffer.alloc(bytes,(code<<4)|code),frameCrc32=crc32(wire).toString(16).padStart(8,'0');
    assert.equal(frameCrc32,expected);
    const filename='ac057-native-'+name+'-600x448.png';
    fs.writeFileSync(path.join(out,filename),png);
    report.states.push({name,filename,code,rgb,wireByte:(code<<4)|code,frameCrc32,pngSha256:createHash('sha256').update(png).digest('hex')});
  }
  fs.writeFileSync(path.join(out,'report.json'),JSON.stringify(report,null,2)+'\n');
  console.log(JSON.stringify(report,null,2));
})().catch(error=>{console.error(error);process.exitCode=1;});
