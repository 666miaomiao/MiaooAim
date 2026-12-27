// Reproducible offline folk-almanac data. See LICENSE and README.md.
const fs=require('node:fs'),path=require('node:path'),crypto=require('node:crypto');
const {Solar,LunarUtil}=require('lunar-javascript');
const version=require('lunar-javascript/package.json').version;
if(version!=='1.7.7')throw Error('Use npm ci with the locked lunar-javascript version');
const first=Date.UTC(1900,0,31)/86400000,last=Date.UTC(2100,11,31)/86400000;
const words=[],ids=new Map();
function id(text){
  if(Buffer.byteLength(text)>511)throw Error('Almanac string exceeds device bound');
  if(!ids.has(text)){ids.set(text,words.length);words.push(text)}
  return ids.get(text);
}
const records=Buffer.alloc((last-first+1)*8);
const samples=[];
for(let index=0;index<=last-first;index++){
  const date=new Date((first+index)*86400000),y=date.getUTCFullYear(),m=date.getUTCMonth()+1,d=date.getUTCDate();
  const lunar=Solar.fromYmd(y,m,d).getLunar();
  const yi=lunar.getDayYi().join(' '),ji=lunar.getDayJi().join(' ');
  const term=lunar.getJieQi()||lunar.getPrevJieQi().getName();
  const off=index*8;
  records.writeUInt16LE(id(yi),off);records.writeUInt16LE(id(ji),off+2);
  records[off+4]=LunarUtil.JIA_ZI.indexOf(lunar.getDayInGanZhi());
  records[off+5]=LunarUtil.JIA_ZI.indexOf(lunar.getMonthInGanZhi());
  records.writeUInt16LE(id(term),off+6);
  if((y===2026 && m===10 && d===9)||index===0||index===last-first||index%4093===0)
    samples.push({y,m,d,yi,ji,term,day:lunar.getDayInGanZhi(),month:lunar.getMonthInGanZhi()});
  if(index%10000===0)console.log('days',index);
}
if(words.length>65535)throw Error('Dictionary exceeds format');
const header=Buffer.alloc(32),offsets=Buffer.alloc(words.length*4);
header.write('MAH1');header.writeInt32LE(first,4);header.writeUInt32LE(last-first+1,8);
header.writeUInt32LE(words.length,12);header.writeUInt32LE(32+records.length,16);
header.writeUInt32LE(32+records.length+offsets.length,20);
let position=0;
const strings=words.map((word,i)=>{offsets.writeUInt32LE(position,i*4);const bytes=Buffer.from(word+'\0');position+=bytes.length;return bytes});
const data=Buffer.concat([header,records,offsets,...strings]);
header.writeUInt32LE(data.length,24);header.copy(data);
fs.writeFileSync(path.join(__dirname,'almanac.bin'),data);
const characters=[...new Set(words.join('')+'老黄历年月日农历闰星期一二三四五六宜忌节气时节民俗参考干支月日甲乙丙丁戊己庚辛壬癸子丑寅卯辰巳午未申酉戌亥数据缺失请更新资源包')].filter(c=>c>'\x7f').sort().join('');
fs.writeFileSync(path.join(__dirname,'characters.txt'),characters+'\n');
fs.writeFileSync(path.join(__dirname,'manifest.json'),JSON.stringify({source:'https://github.com/6tail/lunar-javascript',version,from:'1900-01-31',to:'2100-12-31',bytes:data.length,sha256:crypto.createHash('sha256').update(data).digest('hex'),strings:words.length,samples},null,2)+'\n');
fs.copyFileSync(path.join(__dirname,'node_modules/lunar-javascript/LICENSE'),path.join(__dirname,'LICENSE'));
console.log('Generated',data.length,'bytes,',words.length,'strings,',characters.length,'characters');
