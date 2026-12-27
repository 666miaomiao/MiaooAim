/* Shared window/Worker image processor. No DOM or device writes. */
(function(scope){
'use strict';
// BEGIN GENERATED PANEL CAPABILITIES
const MSP_PANEL_PROFILES = {"34":["jd79665-v1","bwry"],"37":["jd79668-v1","bwry"],"43":["e6-v1","e6"],"44":["ssd2677-v1","bwry"],"49":["e6-gdeh037e01-v1","e6"],"51":["huawei-a1-jd79665-v1","bwry"],"52":["huawei-a1-202511-jd79665-v1","bwry"],"53":["huawei-a0-jd79665-candidate-v1","bwry"],"54":["e6-el073tf1-v1","e6"],"55":["ac073tc1-7c-v1","e7"],"58":["ac057tc1-7c-v1","e7"]};
// END GENERATED PANEL CAPABILITIES
const limits={brightness:[-80,80,0],contrast:[40,260,100],gamma:[55,180,100],shadows:[0,100,0],saturation:[0,160,100],sharp:[0,100,0],dither:[0,160,100],grainSuppression:[0,100,0],blueBoost:[0,100,0],threshold:[40,210,128],neutralProtection:[0,100,0]};
function defaults(mode='color'){return {...Object.fromEntries(Object.entries(limits).map(([k,v])=>[k,v[2]])),dotPattern:'soft',...(mode==='text'?{dither:0,sharp:0}:{})};}
function tuning(value={},mode='color'){
  const out=defaults(mode);
  for(const [k,[lo,hi,fallback]] of Object.entries(limits)){const n=value[k]==null?NaN:Number(value[k]);out[k]=Number.isFinite(n)?Math.min(hi,Math.max(lo,n)):fallback;}
  out.dotPattern=['hybrid','hybridLift','perceptual','regular'].includes(value.dotPattern)?value.dotPattern:'soft';
  if(mode==='text'){out.dither=0;out.sharp=0;out.shadows=0;}
  if(mode!=='color'&&mode!=='tone16')out.saturation=0;
  return out;
}
function composition(value={}){
  const number=(v,d)=>Number.isFinite(Number(v))?Number(v):d;
  return {fit:['contain','cover','stretch'].includes(value.fit)?value.fit:'contain',rot:[0,90,180,270].includes(+value.rot)?+value.rot:0,flipX:!!value.flipX,flipY:!!value.flipY,
    cx:Math.max(0,Math.min(1,number(value.cx,.5))),cy:Math.max(0,Math.min(1,number(value.cy,.5))),zoom:Math.max(1,Math.min(4,number(value.zoom,1)))};
}
function crop(iw,ih,w,h,value){
  const c=composition(value),sw=c.rot%180?ih:iw,sh=c.rot%180?iw:ih;
  let cw=sw,ch=sh,dx=0,dy=0,dw=w,dh=h;
  if(c.fit==='cover'){const scale=Math.max(w/sw,h/sh)*c.zoom;cw=w/scale;ch=h/scale;}
  else if(c.fit==='contain'){const scale=Math.min(w/sw,h/sh);dw=sw*scale;dh=sh*scale;dx=(w-dw)/2;dy=(h-dh)/2;}
  c.cx=c.fit==='cover'?Math.max(cw/sw/2,Math.min(1-cw/sw/2,c.cx)):.5;
  c.cy=c.fit==='cover'?Math.max(ch/sh/2,Math.min(1-ch/sh/2,c.cy)):.5;
  return {...c,sw,sh,cw,ch,dx,dy,dw,dh};
}
function clamp255(v){return Math.max(0,Math.min(255,v));}
function correctedChannel(v,opt){return Math.pow(clamp255(v+opt.brightness)/255,1/Math.max(.35,Math.min(2.4,opt.gamma||1)))*255;}
const JD75_COLOR_PALETTE=[[0,0,0],[255,255,255],[192,57,43],[210,165,24]];
// Keep the firmware/device RGB values separate from the softer reference
// colors used to decide which ink best matches a photograph.
const FOUR_COLOR_PERCEIVED_PALETTE=[[28,31,34],[216,216,210],[127,29,29],[200,183,44]];
// Approximate reflected inks from the supplied nei_web project, not per-panel measurements.
const FOUR_COLOR_REFERENCE_PALETTE=[[30,30,30],[220,215,205],[180,50,50],[200,195,60]];
// White-paper-relative estimates from one A1-202511 screen photo; not colorimeter data.
const HUAWEI_A11_APPEARANCE_PALETTE=[[67,62,60],[177,173,169],[129,61,52],[212,138,64]];
const FOUR_COLOR_BAYER8=[[0,192,48,240,12,204,60,252],[128,64,176,112,140,76,188,124],[32,224,16,208,44,236,28,220],[160,96,144,80,172,108,156,92],[8,200,56,248,4,196,52,244],[136,72,184,120,132,68,180,116],[40,232,24,216,36,228,20,212],[168,104,152,84,164,100,148,88]];
const JD42_PHOTO_PRESET='jd42-photo-v2';
const ID26_PHOTO_PRESET='id26-photo-gray16-v3';
const A51_PHOTO_PRESET='a51-gray16-v2';
const BWR42_PHOTO_PRESET='ssd1619-bwr-single-v2';
const JD42_PHOTO_TUNING=Object.freeze({mode:'color',brightness:0,gamma:110,shadows:15,contrast:100,saturation:100,sharp:0,dither:90,grainSuppression:70,neutralProtection:0,dotPattern:'hybrid',generatedPreset:JD42_PHOTO_PRESET});
function jd75Linear(v){v/=255;return v<=0.04045?v/12.92:Math.pow((v+0.055)/1.055,2.4);}
const JD75_LINEAR_PALETTE=JD75_COLOR_PALETTE.map(c=>c.map(jd75Linear));
const JD75_INK_LUMA=JD75_LINEAR_PALETTE.map(c=>.2126*c[0]+.7152*c[1]+.0722*c[2]);
function linearRgbToOklab(r,g,b){
  const l=Math.cbrt(Math.max(0,.4122214708*r+.5363325363*g+.0514459929*b));
  const m=Math.cbrt(Math.max(0,.2119034982*r+.6806995451*g+.1073969566*b));
  const s=Math.cbrt(Math.max(0,.0883024619*r+.2817188376*g+.6299787005*b));
  return [.2104542553*l+.793617785*m-.0040720468*s,
          1.9779984951*l-2.428592205*m+.4505937099*s,
          .0259040371*l+.7827717662*m-.808675766*s];
}
const FOUR_COLOR_PERCEIVED_OKLAB=FOUR_COLOR_PERCEIVED_PALETTE.map(c=>linearRgbToOklab(jd75Linear(c[0]),jd75Linear(c[1]),jd75Linear(c[2])));

function smoothUnit(value){const t=Math.max(0,Math.min(1,value));return t*t*(3-2*t);}
function neutralConfidence(r,g,b){
  const max=Math.max(r,g,b),chroma=max-Math.min(r,g,b),saturation=max>0?chroma/max:0;
  // Smooth transitions retain pale colors; relative saturation protects dark inks.
  return (1-smoothUnit((chroma-16)/80))*(1-smoothUnit((saturation-.25)/.5));
}

function protectWarmCoverage(coverage,amount){
  const red=coverage[2]*amount,yellow=coverage[3]*amount;
  const white=red*JD75_INK_LUMA[2]+yellow*JD75_INK_LUMA[3];
  coverage[2]-=red;coverage[3]-=yellow;
  // Replace only excess warm coverage with a B/W mixture of equal model luminance.
  coverage[1]+=white;coverage[0]+=red+yellow-white;
}

function fourColorSolidIndex(r,g,b){
  if(r===0&&g===0&&b===0)return 0;
  if(r===255&&g===255&&b===255)return 1;
  if((r===255&&g===0&&b===0)||(r===192&&g===57&&b===43))return 2;
  if((r===255&&g===255&&b===0)||(r===210&&g===165&&b===24))return 3;
  return -1;
}

function processFourColorPerceptual(im,rgb,solidInk,neutral,neutralWeight,p,input){
  const d=im.data,w=im.width,h=im.height,n=w*h;
  const strength=Math.max(0,Math.min(1.6,p.dither/100));
  const protection=Math.max(0,Math.min(1,p.neutralProtection/100));
  const allowed=input.inks||['black','white','red','yellow'];
  const names=['black','white','red','yellow'];
  let current=new Float32Array((w+2)*3),next=new Float32Array((w+2)*3);
  for(let y=0;y<h;y++){
    const step=(y&1)?-1:1;
    for(let x=step===1?0:w-1;x>=0&&x<w;x+=step){
      const i=y*w+x,q=i*3,pix=i*4,e=(x+1)*3;
      const base=linearRgbToOklab(rgb[q],rgb[q+1],rgb[q+2]);
      const isNeutral=!!neutral[i];
      const neutralFactor=neutralWeight?1-protection*neutralWeight[i]/255:1;
      if(isNeutral){current[e]=0;current[e+1]=0;current[e+2]=0;}
      const neutralTone=.2126*rgb[q]+.7152*rgb[q+1]+.0722*rgb[q+2];
      const target=[(isNeutral?neutralTone:base[0])+current[e],isNeutral?0:base[1]*neutralFactor+current[e+1],isNeutral?0:base[2]*neutralFactor+current[e+2]];
      let best=solidInk[i],bestDistance=Infinity;
      if(best<0&&isNeutral){
        best=neutralTone*255>FOUR_COLOR_BAYER8[y&7][x&7]?1:0;
      }else if(best<0){
        for(let k=0;k<4;k++){
          if(!allowed.includes(names[k]))continue;
          const ref=FOUR_COLOR_PERCEIVED_OKLAB[k],dl=target[0]-ref[0],da=target[1]-ref[1],db=target[2]-ref[2];
          const jitter=input.dotPattern==='soft'?0.00035*jd75DotJitter(x,y,k):0;
          const distance=dl*dl*1.15+da*da+db*db+jitter;
          if(distance<bestDistance){bestDistance=distance;best=k;}
        }
      }
      if(best<0)best=1;
      const ink=JD75_COLOR_PALETTE[best];
      d[pix]=ink[0];d[pix+1]=ink[1];d[pix+2]=ink[2];d[pix+3]=255;
      if(solidInk[i]>=0||isNeutral||strength<=0.001)continue;
      const ref=isNeutral?[best,0,0]:FOUR_COLOR_PERCEIVED_OKLAB[best];
      const er=(target[0]-ref[0])*strength,ea=(isNeutral?0:target[1]-ref[1])*strength,eb=(isNeutral?0:target[2]-ref[2])*strength;
      const add=(array,index,weight)=>{array[index]+=er*weight;array[index+1]+=ea*weight;array[index+2]+=eb*weight;};
      add(current,e+step*3,7/16);add(next,e-step*3,3/16);add(next,e,5/16);add(next,e+step*3,1/16);
    }
    const swap=current;current=next;next=swap;next.fill(0);
  }
  return im;
}

function linearRgbToLab(r,g,b){
  const x=(.4124564*r+.3575761*g+.1804375*b)/.95047;
  const y=.2126729*r+.7151522*g+.072175*b;
  const z=(.0193339*r+.119192*g+.9503041*b)/1.08883;
  const delta=6/29,cutoff=delta*delta*delta;
  const f=v=>v>cutoff?Math.cbrt(v):v/(3*delta*delta)+4/29;
  const fx=f(x),fy=f(y),fz=f(z);
  return [116*fy-16,500*(fx-fy),200*(fy-fz)];
}

function deltaE2000Squared(a,b,lightnessWeight=1){
  const rad=Math.PI/180,c1=Math.hypot(a[1],a[2]),c2=Math.hypot(b[1],b[2]);
  const meanC=(c1+c2)/2,g=.5*(1-Math.sqrt(meanC**7/(meanC**7+25**7)));
  const a1=a[1]*(1+g),a2=b[1]*(1+g),cp1=Math.hypot(a1,a[2]),cp2=Math.hypot(a2,b[2]);
  const hue=(aa,bb)=>{const h=Math.atan2(bb,aa);return h<0?h+2*Math.PI:h;};
  const h1=hue(a1,a[2]),h2=hue(a2,b[2]),colored=cp1*cp2>0;
  let dh=colored?h2-h1:0;
  if(dh>Math.PI)dh-=2*Math.PI;else if(dh< -Math.PI)dh+=2*Math.PI;
  let meanH=h1+h2;
  if(colored){
    meanH=(h1+h2)/2;
    if(Math.abs(h1-h2)>Math.PI)meanH+=(h1+h2<2*Math.PI?Math.PI:-Math.PI);
  }
  const dl=b[0]-a[0],dc=cp2-cp1,dH=2*Math.sqrt(cp1*cp2)*Math.sin(dh/2);
  const meanL=(a[0]+b[0])/2,meanCp=(cp1+cp2)/2;
  const t=1-.17*Math.cos(meanH-30*rad)+.24*Math.cos(2*meanH)+
          .32*Math.cos(3*meanH+6*rad)-.20*Math.cos(4*meanH-63*rad);
  const theta=30*rad*Math.exp(-(((meanH/rad-275)/25)**2));
  const rc=2*Math.sqrt(meanCp**7/(meanCp**7+25**7));
  const sl=1+.015*(meanL-50)**2/Math.sqrt(20+(meanL-50)**2);
  const sc=1+.045*meanCp,sh=1+.015*meanCp*t;
  const l=dl/(lightnessWeight*sl),c=dc/sc,h=dH/sh;
  return l*l+c*c+h*h-rc*Math.sin(2*theta)*c*h;
}

const FOUR_COLOR_REFERENCE_LAB=FOUR_COLOR_REFERENCE_PALETTE.map(c=>linearRgbToLab(jd75Linear(c[0]),jd75Linear(c[1]),jd75Linear(c[2])));
const FOUR_COLOR_REFERENCE_LUT=new Int8Array(32*32*32);FOUR_COLOR_REFERENCE_LUT.fill(-1);
const REFERENCE_LINEAR_TO_SRGB=new Uint8Array(4096);
for(let i=0;i<REFERENCE_LINEAR_TO_SRGB.length;i++){
  const v=i/4095;REFERENCE_LINEAR_TO_SRGB[i]=Math.round(255*(v<=.0031308?12.92*v:1.055*v**(1/2.4)-.055));
}
function referenceFourColorIndex(r,g,b){
  const ri=r>>3,gi=g>>3,bi=b>>3,key=(ri<<10)|(gi<<5)|bi;
  let best=FOUR_COLOR_REFERENCE_LUT[key];
  if(best>=0)return best;
  const lab=linearRgbToLab(jd75Linear(ri*8+4),jd75Linear(gi*8+4),jd75Linear(bi*8+4));
  let distance=Infinity;
  for(let k=0;k<4;k++){
    const candidate=deltaE2000Squared(lab,FOUR_COLOR_REFERENCE_LAB[k],.7);
    if(candidate<distance){distance=candidate;best=k;}
  }
  FOUR_COLOR_REFERENCE_LUT[key]=best;
  return best;
}

const HYBRID_TILE_SIZE=64,HYBRID_TILE=new Float32Array(HYBRID_TILE_SIZE*HYBRID_TILE_SIZE*3);
for(let y=0;y<HYBRID_TILE_SIZE;y++)for(let x=0;x<HYBRID_TILE_SIZE;x++)for(let c=0;c<3;c++){
  const sample=(xx,yy)=>jd75DotJitter((xx+HYBRID_TILE_SIZE)%HYBRID_TILE_SIZE,(yy+HYBRID_TILE_SIZE)%HYBRID_TILE_SIZE,c);
  HYBRID_TILE[(y*HYBRID_TILE_SIZE+x)*3+c]=.5*(sample(x,y)-.25*(sample(x-1,y)+sample(x+1,y)+sample(x,y-1)+sample(x,y+1)));
}

function processFourColorHybrid(im,rgb,solidInk,neutral,neutralWeight,p,panelId,compensate=false,generatedPhoto=false){
  const d=im.data,w=im.width,h=im.height,n=w*h;
  const strength=Math.max(0,Math.min(1.6,p.dither/100));
  const grainSuppression=panelId===52||generatedPhoto?Math.max(0,Math.min(1,p.grainSuppression/100)):0;
  const protection=Math.max(0,Math.min(1,p.neutralProtection/100));
  const luma=new Float32Array(n),ideal=[[0,0,0],[1,1,1],[1,0,0],[1,1,0]];
  for(let i=0;i<n;i++){const q=i*3;luma[i]=.2126*rgb[q]+.7152*rgb[q+1]+.0722*rgb[q+2];}
  let current=new Float32Array((w+2)*3),next=new Float32Array((w+2)*3);
  // Generated ID37 photographs use a separate B/W error plane. Colored
  // diffusion can never add warm dots to neutral pixels, and neutral pixels
  // no longer repeat the fixed Bayer 8x8 tile. Other profiles retain their path.
  let monoCurrent=generatedPhoto?new Float32Array(w+2):null,monoNext=generatedPhoto?new Float32Array(w+2):null;
  for(let y=0;y<h;y++){
    const step=y&1?-1:1;
    for(let x=step>0?0:w-1;x>=0&&x<w;x+=step){
      const i=y*w+x,q=i*3,pix=i*4,e=(x+1)*3;
      let best=solidInk[i];
      const tone=compensate?Math.sqrt(luma[i]):luma[i];
      if(best<0&&neutral[i]){
        if(generatedPhoto){
          current[e]=current[e+1]=current[e+2]=0;
          const value=tone+(strength>0?monoCurrent[x+1]:0);
          best=value>=.5?1:0;
          if(strength>0){
            // Unit-gain B/W diffusion preserves very dark gray coverage.
            // Error landing on a solid/color pixel is discarded at that pixel.
            const error=value-best;
            monoCurrent[x+1+step]+=error*7/16;
            monoNext[x+1-step]+=error*3/16;monoNext[x+1]+=error*5/16;monoNext[x+1+step]+=error/16;
          }
        }else best=strength===0?(tone>=.5?1:0):(tone*255>FOUR_COLOR_BAYER8[y&7][x&7]?1:0);
      }
      let target0=rgb[q],target1=rgb[q+1],target2=rgb[q+2];
      if(best<0){
        if(compensate){
          const lift=.55*(tone-luma[i]);
          target0=Math.min(1,target0+lift);target1=Math.min(1,target1+lift);target2=Math.min(1,target2+lift);
        }
        const factor=1-protection*(neutralWeight?neutralWeight[i]/255:0);
        target0=luma[i]+(target0-luma[i])*factor;
        target1=luma[i]+(target1-luma[i])*factor;
        target2=luma[i]+(target2-luma[i])*factor;
        const edge=(x?Math.abs(luma[i]-luma[i-1]):0)+(y?Math.abs(luma[i]-luma[i-w]):0);
        const noise=.12*strength*(1-grainSuppression)*(1+.3*Math.min(1,edge*4));
        const t=(y%HYBRID_TILE_SIZE*HYBRID_TILE_SIZE+x%HYBRID_TILE_SIZE)*3;
        const byte=v=>REFERENCE_LINEAR_TO_SRGB[Math.round(Math.max(0,Math.min(1,v))*4095)];
        best=referenceFourColorIndex(byte(target0+current[e]+noise*HYBRID_TILE[t]),
                                     byte(target1+current[e+1]+noise*HYBRID_TILE[t+1]),
                                     byte(target2+current[e+2]+noise*HYBRID_TILE[t+2]));
        if(strength>0){
          const adaptive=strength*(1-.65*Math.min(1,edge*3));
          const source=[target0,target1,target2];
          for(let c=0;c<3;c++){
            const error=Math.max(-.5,Math.min(.5,source[c]+current[e+c]-ideal[best][c]))*adaptive;
            current[e+step*3+c]+=error*7/16;
            next[e-step*3+c]+=error*3/16;next[e+c]+=error*5/16;next[e+step*3+c]+=error/16;
          }
        }
      }
      const ink=JD75_COLOR_PALETTE[best];
      d[pix]=ink[0];d[pix+1]=ink[1];d[pix+2]=ink[2];d[pix+3]=255;
    }
    const swap=current;current=next;next=swap;next.fill(0);
    if(generatedPhoto){const monoSwap=monoCurrent;monoCurrent=monoNext;monoNext=monoSwap;monoNext.fill(0);}
  }
  return im;
}

// Affine projections onto the palette tetrahedron, its faces, edges and vertices.
// The tiny Gram matrices are inverted once, not for each image pixel.
const JD75_COLOR_HULL=Array.from({length:15},(_,index)=>{
  const ids=[0,1,2,3].filter(k=>(index+1)&(1<<k)),origin=JD75_LINEAR_PALETTE[ids[0]];
  const basis=ids.slice(1).map(k=>JD75_LINEAR_PALETTE[k].map((v,c)=>v-origin[c]));
  const n=basis.length,metric=[.2126,.7152,.0722];
  const matrix=basis.map((b,i)=>[...basis.map(a=>a.reduce((sum,v,c)=>sum+v*b[c]*metric[c],0)),...basis.map((_,j)=>i===j?1:0)]);
  for(let col=0;col<n;col++){
    let pivot=col;
    for(let row=col+1;row<n;row++)if(Math.abs(matrix[row][col])>Math.abs(matrix[pivot][col]))pivot=row;
    [matrix[col],matrix[pivot]]=[matrix[pivot],matrix[col]];
    const scale=matrix[col][col];
    for(let j=0;j<2*n;j++)matrix[col][j]/=scale;
    for(let row=0;row<n;row++)if(row!==col){
      const factor=matrix[row][col];for(let j=0;j<2*n;j++)matrix[row][j]-=factor*matrix[col][j];
    }
  }
  const project=basis.map((_,i)=>[0,1,2].map(c=>basis.reduce((sum,b,j)=>sum+matrix[i][n+j]*b[c]*metric[c],0)));
  return {ids,origin,project};
}).reverse();

function jd75InkCoverage(r,g,b,out,scratch,hasRed=true,hasYellow=true){
  let bestError=Infinity;
  for(const face of JD75_COLOR_HULL){
    if(!hasRed&&face.ids.includes(2)||!hasYellow&&face.ids.includes(3))continue;
    scratch.fill(0);
    let remaining=1,valid=true;
    for(let j=0;j<face.project.length;j++){
      const p=face.project[j],v=p[0]*(r-face.origin[0])+p[1]*(g-face.origin[1])+p[2]*(b-face.origin[2]);
      if(v<-.000001){valid=false;break;}
      scratch[face.ids[j+1]]=Math.max(0,v);remaining-=Math.max(0,v);
    }
    if(!valid||remaining<-.000001)continue;
    scratch[face.ids[0]]=Math.max(0,remaining);
    let rr=0,gg=0,bb=0;
    for(let k=0;k<4;k++){const p=JD75_LINEAR_PALETTE[k];rr+=scratch[k]*p[0];gg+=scratch[k]*p[1];bb+=scratch[k]*p[2];}
    const error=.2126*(r-rr)**2+.7152*(g-gg)**2+.0722*(b-bb)**2;
    if(error<bestError){bestError=error;out.set(scratch);}
    if(error<1e-12)break;
  }
}

// Spatially stable threshold modulation; never alter the propagated color error.
function jd75DotJitter(x,y,ink){
  let h=Math.imul(x+1,0x1f123bb5)^Math.imul(y+1,0x5f356495)^Math.imul(ink+1,0x6c8e9cf5);
  h=Math.imul(h^(h>>>16),0x7feb352d);h=Math.imul(h^(h>>>15),0x846ca68b);
  return ((h^(h>>>16))>>>0)/4294967296-.5;
}

// Void-and-cluster rank mask. Wrap the Gaussian at tile boundaries so a pale
// wash does not acquire seams. Generate once in the browser/worker, on demand.
const fineRankMasks=new Map();
function fineMonoMask(sigma=1.5){
  if(fineRankMasks.has(sigma))return fineRankMasks.get(sigma);
  const side=64,count=side*side,half=count/2;
  const dots=new Uint8Array(count),density=new Int32Array(count);
  const weights=[];
  for(let dy=-4;dy<=4;dy++)for(let dx=-4;dx<=4;dx++)
    weights.push(Math.round(4096*Math.exp(-(dx*dx+dy*dy)/(2*sigma*sigma))));
  function setDot(i,on){
    dots[i]=on;
    const x=i%side,y=i>>6,sign=on?1:-1;
    let k=0;
    for(let dy=-4;dy<=4;dy++){
      const row=((y+dy)&63)*side;
      for(let dx=-4;dx<=4;dx++)density[row+((x+dx)&63)]+=sign*weights[k++];
    }
  }
  function extreme(occupied){
    let best=-1,score=occupied?-Infinity:Infinity;
    for(let i=0;i<count;i++){
      if(dots[i]!==occupied)continue;
      const v=density[i];
      if(occupied?v>score:v<score){score=v;best=i;}
    }
    return best;
  }
  const seed=Array.from({length:count},(_,i)=>({i,value:jd75DotJitter(i%side,i>>6,0)}));
  seed.sort((a,b)=>a.value-b.value);
  for(let i=0;i<half;i++)setDot(seed[i].i,1);
  for(;;){
    const cluster=extreme(1);
    setDot(cluster,0);
    const hole=extreme(0);
    if(density[hole]>=density[cluster]){setDot(cluster,1);break;}
    setDot(hole,1);
  }
  const initialDots=dots.slice(),initialDensity=density.slice(),rank=new Uint16Array(count);
  for(let n=half-1;n>=0;n--){const i=extreme(1);rank[i]=n;setDot(i,0);}
  dots.set(initialDots);density.set(initialDensity);
  for(let n=half;n<count;n++){const i=extreme(0);rank[i]=n;setDot(i,1);}
  fineRankMasks.set(sigma,rank);
  return rank;
}

function ditherFineMono(im,linearRgb,strength){
  const rank=fineMonoMask();
  for(let y=0;y<im.height;y++)for(let x=0;x<im.width;x++){
    const i=y*im.width+x;
    const light=REFERENCE_LINEAR_TO_SRGB[Math.round(linearRgb[i*3]*4095)]/255;
    const threshold=(rank[(y&63)*64+(x&63)]+0.5)/rank.length;
    const cut=strength<=1 ? 0.5+strength*(threshold-0.5)
      : threshold+(strength-1)*(smoothUnit(threshold)-threshold);
    const pixel=light>=cut?255:0;
    im.data[i*4]=im.data[i*4+1]=im.data[i*4+2]=pixel;
    im.data[i*4+3]=255;
  }
  return im;
}

// Model the photographed scene relative to paper white and black. The ink
// estimates are for choosing dots; the framebuffer always uses canonical RGB.
function detailCoordinates(r,g,b){
  return [.299*r+.587*g+.114*b, .7*(r-g), .7*((r+g)*.5-b)];
}
const DETAIL_INKS=FOUR_COLOR_REFERENCE_PALETTE.map(color=>{
  const relative=color.map((v,c)=>(v-FOUR_COLOR_REFERENCE_PALETTE[0][c])/
    (FOUR_COLOR_REFERENCE_PALETTE[1][c]-FOUR_COLOR_REFERENCE_PALETTE[0][c]));
  return detailCoordinates(...relative);
});
const DETAIL_PAIRS=[];
for(let a=0;a<4;a++)for(let b=a+1;b<4;b++){
  const delta=DETAIL_INKS[b].map((v,c)=>v-DETAIL_INKS[a][c]);
  DETAIL_PAIRS.push({a,b,delta,length:delta.reduce((s,v)=>s+v*v,0)});
}

function ditherDetailColor(im,rgb,anchors,opt,microdots){
  // A narrower Gaussian penalizes directly adjacent ink dots more strongly
  // relative to distant dots; the rank histogram and ink mixtures stay fixed.
  const {width:w,height:h,data}=im,rank=fineMonoMask(microdots ? 0.82 : 1.5);
  const original=rgb,stride=w+1,lumaSum=new Float64Array(stride*(h+1));
  for(let y=0;y<h;y++){
    let total=0;
    for(let x=0;x<w;x++){
      const i=(y*w+x)*3;
      const r=REFERENCE_LINEAR_TO_SRGB[Math.round(rgb[i]*4095)]/255;
      const g=REFERENCE_LINEAR_TO_SRGB[Math.round(rgb[i+1]*4095)]/255;
      const b=REFERENCE_LINEAR_TO_SRGB[Math.round(rgb[i+2]*4095)]/255;
      original.set(detailCoordinates(r,g,b),i);
      total+=original[i];
      lumaSum[(y+1)*stride+x+1]=total+lumaSum[y*stride+x+1];
    }
  }
  const coverage=new Float64Array(4),neighbors=[-3,3,-3*w,3*w];
  const baseGrain=.09+.24*opt.grainSuppression/100, strength=opt.dither/100;
  for(let y=0;y<h;y++)for(let x=0;x<w;x++){
    const i=y*w+x,q=i*3;
    let selected=anchors[i];
    if(selected<0){
      let l=original[q],u=original[q+1],v=original[q+2];
      const neutral=Math.abs(u)+Math.abs(v)<.035;
      let edge=0;
      if(x>0&&y>0&&x<w-1&&y<h-1){
        let uSum=2*u,vSum=2*v,weight=2;
        for(const offset of neighbors){
          const j=q+offset, dl=Math.abs(original[j]-l);
          edge=Math.max(edge,dl);
          // Smooth chroma fluctuations within a surface without bleeding
          // across hair, lettering or high-contrast color boundaries.
          const k=Math.max(0,1-10*dl-5*Math.abs(original[j+1]-u)-5*Math.abs(original[j+2]-v));
          uSum+=k*original[j+1];vSum+=k*original[j+2];weight+=k;
        }
        u=uSum/weight;v=vSum/weight;
        const left=Math.max(0,x-3),right=Math.min(w,x+4),top=Math.max(0,y-3),bottom=Math.min(h,y+4);
        const sum=lumaSum[bottom*stride+right]-lumaSum[bottom*stride+left]-
          lumaSum[top*stride+right]+lumaSum[top*stride+left];
        const high=l-sum/((right-left)*(bottom-top));
        // The 7x7 surround recovers small tonal features; taper at hard
        // boundaries and leave near-flat photographic grain unsharpened.
        const boost=(.55+opt.sharp/100)*smoothUnit((Math.abs(high)-.008)/.025)*(1-smoothUnit((Math.abs(high)-.15)/.25));
        l=Math.max(0,Math.min(1,l+Math.max(-.075,Math.min(.075,boost*high))));
      }
      const grain=baseGrain*(1.42-.42*smoothUnit(edge/.12));
      const keepChroma=1-opt.neutralProtection/100*(1-smoothUnit((Math.abs(u)+Math.abs(v)-.04)/.26));
      u*=keepChroma;v*=keepChroma;
      let best=Infinity,pair=DETAIL_PAIRS[0],mix=0;
      for(const candidate of DETAIL_PAIRS){
        if(neutral&&candidate.b!==1)continue;
        const a=DETAIL_INKS[candidate.a],d=candidate.delta;
        const projection=((l-a[0])*d[0]+(u-a[1])*d[1]+(v-a[2])*d[2])/candidate.length;
        // Minimize mean color error plus the variance of the two local inks.
        const t=Math.max(0,Math.min(1,(projection-grain*.5)/(1-grain)));
        const error=(l-a[0]-t*d[0])**2+(u-a[1]-t*d[1])**2+(v-a[2]-t*d[2])**2+
          grain*t*(1-t)*candidate.length;
        if(error<best){best=error;pair=candidate;mix=t;}
      }
      coverage.fill(0);coverage[pair.a]=1-mix;coverage[pair.b]=mix;
      // A third ink is worthwhile when a two-ink mix misses the hue
      // (especially orange and skin). Charge for the extra local variance.
      if(!neutral){
        const a=DETAIL_INKS[pair.a],d=pair.delta;
        const pl=a[0]+mix*d[0],pu=a[1]+mix*d[1],pv=a[2]+mix*d[2];
        const variance=mix*(1-mix)*pair.length;
        let third=-1,amount=0;
        for(let k=0;k<4;k++){
          if(k===pair.a||k===pair.b)continue;
          const dl=DETAIL_INKS[k][0]-pl,du=DETAIL_INKS[k][1]-pu,dv=DETAIL_INKS[k][2]-pv;
          const dist=dl*dl+du*du+dv*dv;
          if(dist<1e-6)continue;
          const t=Math.min(1,((l-pl)*dl+(u-pu)*du+(v-pv)*dv-grain*(dist-variance)*.5)/((1-grain)*dist));
          if(t<.06)continue;
          const error=(l-pl-t*dl)**2+(u-pu-t*du)**2+(v-pv-t*dv)**2+
            grain*((1-t)*variance+t*(1-t)*dist)+.002;
          if(error<best){best=error;third=k;amount=t;}
        }
        if(third>=0){coverage[pair.a]*=1-amount;coverage[pair.b]*=1-amount;coverage[third]=amount;}
      }
      const r=(rank[(y&63)*64+(x&63)]+.5)/rank.length;
      const cut=strength<=1 ? .5+strength*(r-.5) : r+(strength-1)*(smoothUnit(r)-r);
      // Dark-to-light ordering disperses high-contrast minority dots.
      selected=cut<coverage[0]?0:cut<coverage[0]+coverage[2]?2:cut<1-coverage[1]?3:1;
    }
    const ink=JD75_COLOR_PALETTE[selected],pixel=i*4;
    data[pixel]=ink[0];data[pixel+1]=ink[1];data[pixel+2]=ink[2];data[pixel+3]=255;
  }
  return im;
}

// Estimate the paper color on a coarse grid. The upper quantile ignores
// printed strokes, and interpolation avoids boundaries between grid cells.
function normalizeScannedPaper(im){
  const {width:w,height:h,data}=im,cell=24,nx=Math.ceil(w/cell),ny=Math.ceil(h/cell);
  const paper=new Uint8Array(nx*ny),bins=new Uint16Array(256);
  for(let by=0;by<ny;by++)for(let bx=0;bx<nx;bx++){
    bins.fill(0);let samples=0;
    for(let y=by*cell;y<Math.min(h,(by+1)*cell);y++)for(let x=bx*cell;x<Math.min(w,(bx+1)*cell);x++){
      const i=(y*w+x)*4,r=data[i],g=data[i+1],b=data[i+2];
      if(data[i+3]<224||Math.max(r,g,b)-Math.min(r,g,b)>48)continue;
      bins[(77*r+150*g+29*b+128)>>8]++;samples++;
    }
    let white=255;
    if(samples>=16){
      let seen=0;white=0;
      while(white<255&&(seen+=bins[white])<samples*.85)white++;
    }
    paper[by*nx+bx]=Math.max(64,white);
  }
  for(let y=0;y<h;y++)for(let x=0;x<w;x++){
    const i=(y*w+x)*4,r=data[i],g=data[i+1],b=data[i+2];
    if(fourColorSolidIndex(r,g,b)>=0)continue;
    const gx=Math.max(0,Math.min(nx-1,(x+.5)/cell-.5)),x0=Math.floor(gx),x1=Math.min(nx-1,x0+1);
    const gy=Math.max(0,Math.min(ny-1,(y+.5)/cell-.5)),y0=Math.floor(gy),y1=Math.min(ny-1,y0+1);
    const top=paper[y0*nx+x0]+(gx-x0)*(paper[y0*nx+x1]-paper[y0*nx+x0]);
    const bottom=paper[y1*nx+x0]+(gx-x0)*(paper[y1*nx+x1]-paper[y1*nx+x0]);
    const white=top+(gy-y0)*(bottom-top),lum=.299*r+.587*g+.114*b;
    const corrected=255*smoothUnit((lum/white-.66)/.30);
    const neutral=1-smoothUnit((Math.max(r,g,b)-Math.min(r,g,b)-16)/40);
    const delta=neutral*(corrected-lum);
    data[i]=r+delta;data[i+1]=g+delta;data[i+2]=b+delta;
  }
}

function process(im,input={}){
  return processPixels(im,input,false);
}
function processPixels(im,input,photoLayer){
  if(!im||!Number.isInteger(im.width)||!Number.isInteger(im.height)||im.width<1||im.height<1||im.width*im.height>2000000||!im.data||im.data.length!==im.width*im.height*4)throw new Error('Invalid image buffer');
  const mode=['color','mono','text'].includes(input.mode)?input.mode:'color',p=tuning(input,mode);
  const opt={...p,invert:!!input.invert,contrast:p.contrast/100,gamma:p.gamma/100,saturation:mode==='color'?p.saturation/100:0,sharpness:mode==='text'?0:p.sharp/100,dither:mode==='text'?0:p.dither/100};
  const d=im.data,w=im.width,h=im.height,n=w*h;
  const generatedPhoto=input.generatedPreset===JD42_PHOTO_PRESET&&input.panelId===37;
  const detailColor=mode==='color'&&input.panelId===37&&w===400&&h===300&&['detail4','micro4','paper4'].includes(input.dotPattern);
  if(detailColor&&input.dotPattern==='paper4')normalizeScannedPaper(im);
  const rgb=new Float32Array(n*3),neutral=new Uint8Array(n),lut=new Float32Array(256);
  const fourNeutral=['hybrid','hybridLift','perceptual'].includes(input.dotPattern)?new Uint8Array(n):null;
  const solidInk=new Int8Array(n);solidInk.fill(-1);
  const contrast=Math.max(0.2,Math.min(3,opt.contrast));
  const saturation=Math.max(0,Math.min(1.6,opt.saturation==null?1:opt.saturation));
  const strength=Math.max(0,Math.min(1.6,opt.dither));
  const modulation=opt.dotPattern==='soft'?0.65*Math.min(1,strength):0;
  const protection=mode==='color'?p.neutralProtection/100:0;
  const neutralWeight=protection>0?new Uint8Array(n):null;
  for(let v=0;v<256;v++)lut[v]=jd75Linear(clamp255((correctedChannel(v,opt)-128)*contrast+128));
  for(let i=0;i<n;i++){
    const p=i*4,q=i*3,a=d[p+3]/255;
    let r=d[p]*a+255*(1-a),g=d[p+1]*a+255*(1-a),b=d[p+2]*a+255*(1-a);
    if(opt.invert){r=255-r;g=255-g;b=255-b;}
    if(neutralWeight)neutralWeight[i]=Math.round(neutralConfidence(r,g,b)*255);
    // Original neutral text/gray cannot acquire colored dots from its neighbours.
    neutral[i]=Math.max(r,g,b)-Math.min(r,g,b)<=2||saturation===0?1:0;
    if(fourNeutral)fourNeutral[i]=Math.max(r,g,b)-Math.min(r,g,b)<=24?1:0;
    const toneR=clamp255((correctedChannel(r,opt)-128)*contrast+128);
    const toneG=clamp255((correctedChannel(g,opt)-128)*contrast+128);
    const toneB=clamp255((correctedChannel(b,opt)-128)*contrast+128);
    solidInk[i]=mode==='color'
      ? solidPaletteIndex(toneR,toneG,toneB,JD75_COLOR_PALETTE,input.inks)
      : (toneR<=32&&toneG<=32&&toneB<=32?0:
         toneR>=223&&toneG>=223&&toneB>=223?1:-1);
    if(['hybrid','hybridLift','perceptual'].includes(input.dotPattern)&&mode==='color'&&(!input.inks||input.inks.includes('red')&&input.inks.includes('yellow')))
      solidInk[i]=fourColorSolidIndex(toneR,toneG,toneB);
    if(generatedPhoto||detailColor)solidInk[i]=fourColorSolidIndex(r,g,b);
    r=lut[Math.round(r)];g=lut[Math.round(g)];b=lut[Math.round(b)];
    const y=.2126*r+.7152*g+.0722*b;
    rgb[q]=neutral[i]?y:Math.max(0,Math.min(1,y+(r-y)*saturation));
    rgb[q+1]=neutral[i]?y:Math.max(0,Math.min(1,y+(g-y)*saturation));
    rgb[q+2]=neutral[i]?y:Math.max(0,Math.min(1,y+(b-y)*saturation));
    const lift=mode==='text'?0:opt.shadows/100*y*(1-y)*(1-y);
    for(let c=0;c<3;c++)rgb[q+c]=Math.min(1,rgb[q+c]+lift);
  }
  if(detailColor)return ditherDetailColor(im,rgb,solidInk,p,input.dotPattern!=='detail4');
  if(mode==='text'){
    const threshold=jd75Linear(p.threshold);
    for(let i=0;i<n;i++){const value=rgb[i*3]<threshold?0:255;d[i*4]=d[i*4+1]=d[i*4+2]=value;d[i*4+3]=255;}
    return im;
  }
  if(opt.sharpness>0){
    const luma=new Float32Array(n),amount=Math.min(1.2,opt.sharpness);
    for(let i=0;i<n;i++)luma[i]=.2126*rgb[i*3]+.7152*rgb[i*3+1]+.0722*rgb[i*3+2];
    for(let y=1;y<h-1;y++)for(let x=1;x<w-1;x++){
      const i=y*w+x;
      if(luma[i]===0||luma[i]===1)continue;
      if(neutral[i]&&(!neutral[i-1]||!neutral[i+1]||!neutral[i-w]||!neutral[i+w]))continue;
      const delta=amount*(4*luma[i]-luma[i-1]-luma[i+1]-luma[i-w]-luma[i+w]);
      for(let c=0;c<3;c++)rgb[i*3+c]=Math.max(0,Math.min(1,rgb[i*3+c]+delta));
    }
  }
  if(mode==='mono'&&input.dotPattern==='fine'&&input.panelId===37&&w===400&&h===300)
    return ditherFineMono(im,rgb,strength);
  const nativeGraySize=(input.panelId===26&&w===400&&h===300)||(input.panelId===61&&w===648&&h===480);
  if(mode==='mono'&&input.nativeGray16&&(nativeGraySize||photoLayer)){
    if(input.panelId===26&&input.id26Paper)return quantizeId26Photo(im,rgb);
    for(let i=0;i<n;i++){
      const value=REFERENCE_LINEAR_TO_SRGB[Math.round(rgb[i*3]*4095)];
      const shade=17*Math.round(value/17),at=4*i;
      d[at]=d[at+1]=d[at+2]=shade;d[at+3]=255;
    }
    return im;
  }
  if(mode==='color'&&['hybrid','hybridLift'].includes(input.dotPattern)&&(!input.inks||input.inks.includes('red')&&input.inks.includes('yellow')))
    return processFourColorHybrid(im,rgb,solidInk,fourNeutral,neutralWeight,p,input.panelId,input.dotPattern==='hybridLift'&&input.panelId===52,generatedPhoto);
  if(mode==='color'&&input.dotPattern==='perceptual'&&(!input.inks||input.inks.includes('red')&&input.inks.includes('yellow')))
    return processFourColorPerceptual(im,rgb,solidInk,fourNeutral,neutralWeight,p,input);
  // Project into the reproducible gamut first, then diffuse ink-coverage error
  // using the existing Floyd-Steinberg 7/3/5/1 rule on alternating rows.
  let current=new Float32Array((w+2)*4),next=new Float32Array((w+2)*4);
  const coverage=new Float32Array(4),scratch=new Float32Array(4),value=new Float32Array(4);
  for(let y=0;y<h;y++){
    const step=(y&1)?-1:1;
    for(let x=step===1?0:w-1;x>=0&&x<w;x+=step){
      const i=y*w+x,q=i*3,p=i*4,e=(x+1)*4;
      if(solidInk[i]>=0){
        coverage.fill(0);coverage[solidInk[i]]=1;
      }else if(neutral[i]){
        coverage[0]=1-rgb[q];coverage[1]=rgb[q];coverage[2]=coverage[3]=0;
      }else jd75InkCoverage(rgb[q],rgb[q+1],rgb[q+2],coverage,scratch,
        !input.inks||input.inks.includes('red'),!input.inks||input.inks.includes('yellow'));
      if(neutralWeight&&neutralWeight[i])protectWarmCoverage(coverage,protection*neutralWeight[i]/255);
      let best=solidInk[i],bestValue=-Infinity;
      if(best<0)for(let k=0;k<4;k++){
        value[k]=Math.max(-1,Math.min(2,coverage[k]+current[e+k]));
        const decision=value[k]+(modulation?modulation*jd75DotJitter(x,y,k):0);
        if(coverage[k]>0&&decision>bestValue){bestValue=decision;best=k;}
      }else for(let k=0;k<4;k++)value[k]=coverage[k];
      const ink=JD75_COLOR_PALETTE[best];
      d[p]=ink[0];d[p+1]=ink[1];d[p+2]=ink[2];d[p+3]=255;
      for(let k=0;k<4;k++){
        // Drop ink errors at source boundaries that cannot use that ink.
        const error=coverage[k]===0||coverage[k]===1?0:Math.max(-1,Math.min(1,value[k]-(k===best?1:0)))*strength;
        current[e+step*4+k]+=error*7/16;
        next[e-step*4+k]+=error*3/16;next[e+k]+=error*5/16;next[e+step*4+k]+=error/16;
      }
    }
    const swap=current;current=next;next=swap;next.fill(0);
  }
  return im;
}


const E6_FS_NEAR_PALETTE = [[2,2,2],[190,200,200],[205,202,0],[135,19,0],[5,64,158],[39,102,60]];
const E6_FS_OUT_PALETTE = [[0,0,0],[255,255,255],[255,232,0],[196,36,28],[20,80,185],[40,150,90]];
// Canonical export RGB, not the AC073TC1 optical Lab values or a measured palette.
const AC073_PALETTE=[[0,0,0],[255,255,255],[255,0,0],[255,255,0],[0,0,255],[0,255,0],[255,128,0]];
// AC073TC1 PDF p19 (printed p16), 24 C typical Lab. The PDF does not specify
// the reference white: D65 is an explicit candidate assumption, not calibration.
const AC073_OPTICAL_LAB=[[17.6,8.3,-8.9],[70.6,-.4,2.4],[37.6,35.9,17.4],
  [65.5,-6.7,46.4],[28,9.2,-25],[38.3,-26,13.4],[44.4,30,24.9]];
// AC057TC1 / AB1024-EGA final v1.0, printed p13 (PDF p16), 24 C.
// Semantic order: black, white, red, yellow, blue, green, orange. D65 is
// an explicit preview/matching assumption, not calibration of this panel.
const AC057_OPTICAL_LAB=[[21.7,5.2,-10.1],[70.3,-.3,.6],[37.3,32.4,11.8],
  [64.1,-4.5,48.5],[29.1,6.9,-20.6],[39.6,-25.4,11.2],[46.1,24.3,23.3]];
function labD65ToSrgb([l,a,b]){
  const y=(l+16)/116,delta=6/29,inv=t=>t>delta?t*t*t:3*delta*delta*(t-4/29);
  const x=.95047*inv(y+a/500),yy=inv(y),z=1.08883*inv(y-b/200);
  return [3.2404542*x-1.5371385*yy-.4985314*z,
    -.969266*x+1.8760108*yy+.041556*z,.0556434*x-.2040259*yy+1.0572252*z]
    .map(v=>Math.round(clamp255(255*(v<=.0031308?12.92*v:1.055*v**(1/2.4)-.055))));
}
const AC073_OPTICAL_RGB=AC073_OPTICAL_LAB.map(labD65ToSrgb);
const AC057_OPTICAL_RGB=AC057_OPTICAL_LAB.map(labD65ToSrgb);
// Map source black/white into the nominal panel range once, before the upstream
// FS kernel. Keep semantic PNG colors separate from these matching targets.
function relativeRgbTable(palette){return Array.from({length:3},(_,c)=>{
  const black=jd75Linear(palette[0][c]),white=jd75Linear(palette[1][c]);
  return Uint8Array.from({length:256},(_,v)=>{
    const linear=black+(white-black)*jd75Linear(v);
    return Math.round(clamp255(255*(linear<=.0031308?12.92*linear:1.055*linear**(1/2.4)-.055)));
  });
});}
const AC073_RELATIVE_RGB=relativeRgbTable(AC073_OPTICAL_RGB);
const AC057_RELATIVE_RGB=relativeRgbTable(AC057_OPTICAL_RGB);
function ac073RelativeRgb(rgb,table=AC073_RELATIVE_RGB){return rgb.map((v,c)=>table[c][v]);}
function ac073BlueBoost(rgb,amount){
  if(!amount)return rgb;
  const [r,g,b]=rgb,chroma=b-Math.min(r,g);
  if(b<=r||b<=g||chroma<=20)return rgb;
  const hue=240+60*(r-g)/chroma;
  // A bounded blue-only preference, not measured color calibration. Fade out
  // at cyan/violet, faint highlights and saturated deep blue to keep their detail.
  const weight=amount/100*smoothUnit((hue-190)/25)*(1-smoothUnit((hue-240)/10))*
    smoothUnit((chroma-20)/32)*(1-smoothUnit((chroma/b-.75)/.2));
  if(!weight)return rgb;
  const luma=.2126*r+.7152*g+.0722*b;
  let gain=1+.5*weight;
  for(const v of rgb)if(v>luma)gain=Math.min(gain,(255-luma)/(v-luma));
    else if(v<luma)gain=Math.min(gain,luma/(luma-v));
  return rgb.map((v,k)=>Math.round(clamp255((luma+(v-luma)*gain-(k===1?chroma*.16*weight:0))*(1-.10*weight))));
}
function ac073SpecNeutral(rgb){
  const blueHighlight=Math.max(...rgb)>=208&&rgb[2]-rgb[0]>=8&&rgb[2]-rgb[1]>=4;
  return ac073Neutral(rgb)&&!blueHighlight;
}
function ac073SpecMatch(profile,params){return profile?.id===55&&profile.family==='e7'&&['ac073-spec-fs','ac073-spec-atkinson'].includes(params?.el073Algorithm);}
function ac057SpecMatch(profile,params){return profile?.id===58&&profile.family==='e7'&&['ac057-spec-fs','ac057-spec-atkinson'].includes(params?.el073Algorithm);}
function algorithmRevision(profile,params,mode='color'){
  if(supportsJd37Tone16(profile)&&mode==='tone16')
    return params?.dotPattern==='portrait16'?(params.cleanBackdrop===true?'jd37-l04-tone16-clean-v1':'jd37-l04-tone16-portrait-v3'):
      params?.dotPattern==='adaptive16'?'jd37-l04-tone16-adaptive-v1':'jd37-l04-tone16-v1';
  if(profile?.hinkPortrait&&mode==='hinkPortrait')return 'a51-portrait-lift-v1';
  if(profile?.bwrPhotoV1&&mode==='bwrV1')return 'ssd1619-bwr-fade';
  if(profile?.bwrPhotoV2&&mode==='bwrV2')return 'ssd1619-bwr-single-v2';
  if(profile?.gray16 && mode==='gray16')return profile.id===61?'a51-gray16-v2':'id26-paper-photo-v1';
  if(profile?.id===37 && mode==='color' && params?.dotPattern==='paper4')return 'jd37-paper-color-v1';
  if(profile?.id===37 && mode==='color' && params?.dotPattern==='micro4')return 'jd37-micro-color-v1';
  if(profile?.id===37 && mode==='color' && params?.dotPattern==='detail4')return 'jd37-detail-color-v1';
  if(profile?.id===37 && mode==='mono' && params?.dotPattern==='fine')return 'jd37-fine-mono-v1';
  if(profile?.id===37 && mode==='gray4')return 'jd37-gray4-2bpp-v1';
  if(mode==='color'&&ac057SpecMatch(profile,params))return params.el073Algorithm==='ac057-spec-atkinson'?'ac057-relative-atkinson-v1':'ac057-relative-fs-v1';
  if(mode!=='color'||!ac073SpecMatch(profile,params))return null;
  const base=params.el073Algorithm==='ac073-spec-atkinson'?'ac073-relative-atkinson-v1':'ac073-relative-v2';
  const boost=Number(params.blueBoost);
  return base+(Number.isFinite(boost)&&boost>0?'-blue-v1':'');
}
const AC073_LEGACY=[[196,36,28],[255,232,0],[20,80,185],[40,150,90],[192,35,42],[242,197,35],[28,79,165],[34,120,65]];
function ac073Exact(rgb,legacy=false){
  const exact=AC073_PALETTE.findIndex(c=>c.every((v,i)=>v===rgb[i]));
  if(exact>=0||!legacy)return exact;
  const old=AC073_LEGACY.findIndex(c=>c.every((v,i)=>v===rgb[i]));
  return old<0?-1:old%4+2;
}
function ac073Neutral(rgb){const high=Math.max(...rgb),chroma=high-Math.min(...rgb);return chroma===0||(chroma<=16&&chroma*5<=high*2);}
function ac073ReduceGrain(rgb,amount){
  if(!amount||!ac073Neutral(rgb))return rgb;
  const strength=Math.max(0,Math.min(1,amount/100));
  const luma=(rgb[0]*77+rgb[1]*150+rgb[2]*29+128)>>8;
  // Optional endpoint compression for illustration paper/shadows, not a blur.
  // Midtones and chromatic pixels outside the neutral gate keep their source tone.
  const value=luma>=208?Math.min(255,208+(luma-208)*47/(47-32*strength)):
    luma<=48?Math.max(0,48-(48-luma)*48/(48-12*strength)):luma;
  return [Math.round(value),Math.round(value),Math.round(value)];
}
function ac073Native(im,opt){
  if(opt.brightness!==0||opt.contrast!==1||opt.gamma!==1||opt.sharp!==0||opt.saturation<100)return false;
  for(let p=0;p<im.data.length;p+=4)if(im.data[p+3]!==255||ac073Exact(im.data.subarray(p,p+3),true)<0)return false;
  for(let p=0;p<im.data.length;p+=4)im.data.set(AC073_PALETTE[ac073Exact(im.data.subarray(p,p+3),true)],p);
  return true;
}
function el073ExactInk(r,g,b){
  return E6_FS_OUT_PALETTE.findIndex(c=>c[0]===r&&c[1]===g&&c[2]===b);
}
function el073Saturation(rgb,percent){
  if(percent===100||Math.max(...rgb)-Math.min(...rgb)<=8)return rgb;
  let gain=percent/100;
  if(gain>1){
    // Native ink data must not be re-quantized by an enhancement-only setting.
    if(el073ExactInk(...rgb)>=0)return rgb;
    const warm=rgb[0]>160&&rgb[0]>rgb[1]&&rgb[1]>rgb[2]&&rgb[0]-rgb[1]<100;
    if(warm)gain=1+(gain-1)*.45;
  }
  const luma=.2126*rgb[0]+.7152*rgb[1]+.0722*rgb[2];
  // Limit the gain before clipping, preserving the RGB hue direction.
  for(const c of rgb)if(c>luma)gain=Math.min(gain,(255-luma)/(c-luma));
    else if(c<luma)gain=Math.min(gain,luma/(luma-c));
  return rgb.map(c=>Math.round(clamp255(luma+(c-luma)*gain)));
}
const EL073_ALGORITHMS=['q4','opendisplay-fs','opendisplay-burkes','opendisplay-dbs'];
const EL073_PRESETS={natural:{},vivid:{saturation:135,contrast:108},soft:{saturation:90,contrast:92,gamma:105},detail:{saturation:110,contrast:104,sharp:15},lowNoise:{grainSuppression:70}};
function profileTuning(profile,value={},mode='color'){
  const out=tuning(value,mode);
  if(mode==='tone16'&&supportsJd37Tone16(profile)){
    out.dotPattern=['adaptive16','portrait16'].includes(value.dotPattern)?value.dotPattern:'soft';
    if(value.grainSuppression==null)out.grainSuppression=100;
    if(out.dotPattern==='portrait16'&&out.dither>0&&value.cleanBackdrop===true)out.cleanBackdrop=true;
  }
  if(profile?.id===37&&mode==='mono'&&value.dotPattern==='fine')out.dotPattern='fine';
  if(profile?.id===37&&mode==='color'&&['detail4','micro4','paper4'].includes(value.dotPattern))out.dotPattern=value.dotPattern;
  if([54,55,58].includes(profile?.id)&&mode==='color')out.el073Algorithm=EL073_ALGORITHMS.includes(value.el073Algorithm)||
    (profile.family==='e7'&&value.el073Algorithm==='opendisplay-atkinson')||
    (profile.id===55&&profile.family==='e7'&&['ac073-spec-fs','ac073-spec-atkinson'].includes(value.el073Algorithm))||
    (profile.id===58&&profile.family==='e7'&&['ac057-spec-fs','ac057-spec-atkinson'].includes(value.el073Algorithm))?value.el073Algorithm:'q4';
  if(mode!=='color'||!ac073SpecMatch(profile,out))out.blueBoost=0;
  return out;
}
function needsDitherWorker(profile,params,mode){
  return [54,55,58].includes(profile?.id)&&mode==='color'&&profileTuning(profile,params,mode).el073Algorithm!=='q4';
}
function el073Preset(profile,name,algorithm='q4'){
  if(![54,55,58].includes(profile?.id)||!Object.hasOwn(EL073_PRESETS,name)||(name==='lowNoise'&&profile.family!=='e7'))throw Error('Invalid effect preset');
  return profileTuning(profile,{...profileDefaults(profile,'color'),...EL073_PRESETS[name],el073Algorithm:algorithm},'color');
}
function el073PresetName(profile,params){
  if(![54,55,58].includes(profile?.id))return 'custom';
  return Object.keys(EL073_PRESETS).filter(name=>name!=='lowNoise'||profile.family==='e7').find(name=>{
    const preset=el073Preset(profile,name);
    return Object.keys(limits).every(key=>params[key]===preset[key]);
  })||'custom';
}

const JD37_SCENES={
  natural:{},
  portrait:{grainSuppression:72,neutralProtection:25,contrast:98,saturation:97,shadows:7,sharp:15},
  landscape:{grainSuppression:50,shadows:6,saturation:108,sharp:32},
  illustration:{grainSuppression:95,saturation:108,dither:75},
  chart:{grainSuppression:90,dither:20,contrast:110,sharp:20},
  scan:{dotPattern:'paper4',grainSuppression:85,dither:50,sharp:10}
};
function jd37ScenePreset(profile,name){
  if(profile?.id!==37||!Object.hasOwn(JD37_SCENES,name))throw Error('Invalid ID37 scene preset');
  return {...profileDefaults(profile,'color'),dotPattern:'micro4',grainSuppression:65,...JD37_SCENES[name]};
}
function jd37SceneName(profile,params){
  if(profile?.id!==37||!['micro4','paper4'].includes(params?.dotPattern))return 'custom';
  return Object.keys(JD37_SCENES).find(name=>{
    const preset=jd37ScenePreset(profile,name);
    return preset.dotPattern===params.dotPattern&&Object.keys(limits).every(key=>preset[key]===params[key]);
  })||'custom';
}
function ditherEl073OpenDisplay(im,profile,opt){
  if(!scope.OpenDisplayDither?.ditherImage)throw Error('OpenDisplay module unavailable');
  if(im.width*im.height>384000)throw Error('EL073TF1 image exceeds panel size');
  const colors=profilePalette(profile),names=profile.inks;
  const seven=profile.family==='e7';
  const ac057=ac057SpecMatch(profile,opt),spec=ac057||ac073SpecMatch(profile,opt);
  const matching=ac057?AC057_OPTICAL_RGB:spec?AC073_OPTICAL_RGB:colors;
  const relative=ac057?AC057_RELATIVE_RGB:AC073_RELATIVE_RGB;
  if(seven&&ac073Native(im,opt))return im;
  const gray=seven?new Int16Array(im.width*im.height).fill(-1):null;
  const anchors=spec?new Int8Array(im.width*im.height).fill(-1):null;
  const sourceLuma=spec?new Uint8Array(im.width*im.height):null;
  // Preserve previously encoded PNGs with neutral tone settings, including vivid saturation.
  if(!seven&&opt.brightness===0&&opt.contrast===1&&opt.gamma===1&&opt.sharp===0&&opt.saturation>=100){
    let native=true;
    for(let p=0;p<im.data.length;p+=4)if(im.data[p+3]!==255||el073ExactInk(im.data[p],im.data[p+1],im.data[p+2])<0){native=false;break;}
    if(native)return im;
  }
  applySharpen(im.data,im.width,im.height,opt.sharp/100);
  for(let p=0;p<im.data.length;p+=4){
    const a=im.data[p+3]/255;
    let rgb=el073Saturation([0,1,2].map(k=>Math.round(clamp255((correctedChannel(im.data[p+k]*a+255*(1-a),opt)-128)*opt.contrast+128))),opt.saturation);
    if(seven&&(!spec||ac073SpecNeutral(rgb)))rgb=ac073ReduceGrain(rgb,opt.grainSuppression);
    if(anchors)anchors[p/4]=ac073Exact(rgb);
    const v=(rgb[0]*77+rgb[1]*150+rgb[2]*29+128)>>8;
    if(sourceLuma)sourceLuma[p/4]=v;
    if(seven&&(spec?ac073SpecNeutral(rgb):ac073Neutral(rgb))){rgb.fill(v);gray[p/4]=v;}
    if(spec)rgb=anchors[p/4]>=0?matching[anchors[p/4]]:ac073RelativeRgb(ac057?rgb:ac073BlueBoost(rgb,opt.blueBoost),relative);
    im.data.set([...rgb,255],p);
  }
  // Match appearance if requested, but always export semantic RGB, never optical RGB.
  const palette={colors:Object.fromEntries(names.map((name,i)=>[name,{r:matching[i][0],g:matching[i][1],b:matching[i][2]}])),accent:'red'};
  const mode=['opendisplay-atkinson','ac073-spec-atkinson','ac057-spec-atkinson'].includes(opt.el073Algorithm)?scope.OpenDisplayDither.DitherMode.ATKINSON:
    (spec||opt.el073Algorithm==='opendisplay-fs')?scope.OpenDisplayDither.DitherMode.FLOYD_STEINBERG:scope.OpenDisplayDither.DitherMode.BURKES;
  const result=scope.OpenDisplayDither.ditherImage(im,palette,{
    mode,serpentine:true,
    exposure:1,saturation:1,shadows:0,highlights:0,tone:'off',gamut:'off',
    dbs:opt.el073Algorithm==='opendisplay-dbs'?{maxPasses:2,viewingDistanceCm:40,ppi:127}:false
  });
  if(result.width!==im.width||result.height!==im.height||result.indices?.length!==im.width*im.height||result.palette?.length!==names.length)throw Error('Invalid OpenDisplay result');
  const semantic=result.palette.map(rgb=>{
    const i=matching.findIndex(c=>c[0]===rgb.r&&c[1]===rgb.g&&c[2]===rgb.b);
    if(i<0)throw Error('Unknown OpenDisplay ink');
    return colors[i];
  });
  // Neutral pixels must remain BW, but must not silently turn every kernel into Bayer.
  // Run the selected upstream diffusion kernel with its actual two-color palette.
  let mono=null;
  const monoColors=spec?matching.slice(0,2):AC073_PALETTE.slice(0,2);
  if(gray&&gray.some(v=>v>=0)){
    const data=new Uint8ClampedArray(im.data.length);
    for(let i=0;i<gray.length;i++){
      const p=i*4,v=gray[i]>=0?gray[i]:sourceLuma?sourceLuma[i]:(im.data[p]*77+im.data[p+1]*150+im.data[p+2]*29+128)>>8;
      const rgb=spec?ac073RelativeRgb([v,v,v],relative):[v,v,v];
      data.set([...rgb,255],p);
    }
    const monoPalette=spec?{colors:Object.fromEntries(['black','white'].map((name,i)=>[name,{r:monoColors[i][0],g:monoColors[i][1],b:monoColors[i][2]}])),accent:'white'}:
      scope.OpenDisplayDither.ColorScheme.MONO;
    mono=scope.OpenDisplayDither.ditherImage({width:im.width,height:im.height,data},monoPalette,{
      mode,serpentine:true,exposure:1,saturation:1,shadows:0,highlights:0,tone:'off',gamut:'off',dbs:false
    });
    if(mono.width!==im.width||mono.height!==im.height||mono.indices?.length!==gray.length||
      mono.palette?.length!==2||new Set(mono.palette.map(c=>c.r)).size!==2||
      mono.palette.some(rgb=>!monoColors.some(c=>c[0]===rgb.r&&c[1]===rgb.g&&c[2]===rgb.b)))throw Error('Invalid OpenDisplay neutral result');
  }
  for(let i=0;i<result.indices.length;i++){
    const bw=mono&&gray[i]>=0?mono.palette[mono.indices[i]]:null;
    if(mono&&gray[i]>=0&&!bw)throw Error('Invalid OpenDisplay neutral index');
    const rgb=anchors&&anchors[i]>=0?colors[anchors[i]]:bw?AC073_PALETTE[monoColors.findIndex(c=>c[0]===bw.r&&c[1]===bw.g&&c[2]===bw.b)]:semantic[result.indices[i]];
    if(!rgb)throw Error('Invalid OpenDisplay ink index');
    im.data.set([...rgb,255],i*4);
  }
  return im;
}
function ditherEl073tf1(im,opt,seven=false){
  // ID54 has no measured reflectance palette yet. Use the same reference RGB
  // for matching and error feedback; do not borrow the darker 3.7-inch palette.
  const d=im.data,w=im.width,h=im.height,strength=Math.max(0,Math.min(1.6,opt.dither));
  const palette=seven?AC073_PALETTE:E6_FS_OUT_PALETTE;
  let current=new Int16Array((w+2)*3),next=new Int16Array((w+2)*3);
  const add=(a,i,v)=>{a[i]=Math.max(-32768,Math.min(32767,a[i]+v));};
  for(let y=0;y<h;y++){
    const step=(y&1)?-1:1;
    for(let x=step>0?0:w-1;x>=0&&x<w;x+=step){
      const p=(y*w+x)*4,e=(x+1)*3,a=d[p+3]/255;
      let rgb=[0,1,2].map(k=>Math.round(clamp255((correctedChannel(d[p+k]*a+255*(1-a),opt)-128)*opt.contrast+128)));
      rgb=el073Saturation(rgb,opt.saturation);
      if(seven)rgb=ac073ReduceGrain(rgb,opt.grainSuppression);
      const exact=seven?ac073Exact(rgb):el073ExactInk(...rgb),neutral=seven?ac073Neutral(rgb):Math.max(...rgb)-Math.min(...rgb)<=8;
      if(neutral){const v=(rgb[0]*77+rgb[1]*150+rgb[2]*29+128)>>8;rgb=[v,v,v];}
      const incoming=neutral?Math.trunc((current[e]*77+current[e+1]*150+current[e+2]*29)/256):0;
      const target=rgb.map((v,k)=>Math.max(-4096,Math.min(8160,v*16+(neutral?incoming:current[e+k]))));
      let chosen=exact,distance=Infinity;
      if(chosen<0)for(let k=0;k<(neutral?2:palette.length);k++){
        const ink=palette[k];
        const error=target.reduce((s,v,c)=>s+(v-ink[c]*16)**2,0);
        if(error<distance){distance=error;chosen=k;}
      }
      const ink=palette[chosen];
      d[p]=ink[0];d[p+1]=ink[1];d[p+2]=ink[2];d[p+3]=255;
      if(exact>=0||strength<=0.001)continue;
      for(let c=0;c<3;c++){
        const error=Math.trunc((target[c]-ink[c]*16)*strength);
        add(current,e+step*3+c,Math.trunc(error*7/16));
        add(next,e-step*3+c,Math.trunc(error*3/16));
        add(next,e+c,Math.trunc(error*5/16));
        add(next,e+step*3+c,Math.trunc(error/16));
      }
    }
    [current,next]=[next,current];next.fill(0);
  }
  return im;
}
function solidPaletteIndex(r,g,b,palette,inks){
  const max=Math.max(r,g,b),min=Math.min(r,g,b),chroma=max-min;
  if(max<=32)return 0;
  if(min>=223)return 1;
  if(palette.length===4){
    if(r===255&&g===0&&b===0)return 2;
    if(r===255&&g===255&&b===0)return 3;
  }
  if(chroma<80)return -1;
  const names=['black','white','red','yellow','blue','green'];
  let best=-1,bestErr=90*90;
  for(let i=2;i<palette.length;i++){
    if(inks&&!inks.includes(names[i]))continue;
    const p=palette[i],dr=r-p[0],dg=g-p[1],db=b-p[2],err=dr*dr+dg*dg+db*db;
    if(err<=bestErr){bestErr=err;best=i;}
  }
  return best;
}
function applySharpen(data,w,h,amount){
  if(amount<=0) return;
  const src=new Uint8ClampedArray(data);
  const a=Math.min(1.2,amount);
  for(let y=1;y<h-1;y++){
    for(let x=1;x<w-1;x++){
      const p=(y*w+x)*4;
      for(let c=0;c<3;c++){
        const center=src[p+c]*5;
        const around=src[p-4+c]+src[p+4+c]+src[p-w*4+c]+src[p+w*4+c];
        const sharp=center-around;
        data[p+c]=Math.max(0,Math.min(255,src[p+c]*(1-a)+sharp*a));
      }
    }
  }
}
function nearestE6FsColor(r,g,b){
  let best=0,bestErr=Infinity;
  for(let i=0;i<E6_FS_NEAR_PALETTE.length;i++){
    const p=E6_FS_NEAR_PALETTE[i];
    const dr=r-p[0],dg=g-p[1],db=b-p[2];
    const err=dr*dr+dg*dg+db*db;
    if(err<bestErr){bestErr=err;best=i;}
  }
  return best;
}
function ditherPreviewE6SixColor(ctx,im,opt){
  const d=im.data,w=im.width,h=im.height;
  const contrast=Math.max(0.2,Math.min(3,opt.contrast));
  const strength=Math.max(0,Math.min(2,opt.dither));
  const rb=new Float32Array(w*h);
  const gb=new Float32Array(w*h);
  const bb=new Float32Array(w*h);
  const solidInk=new Int8Array(w*h);solidInk.fill(-1);
  for(let i=0;i<w*h;i++){
    let r=d[i*4],g=d[i*4+1],b=d[i*4+2],a=d[i*4+3];
    if(a<128){r=255;g=255;b=255;}
    if(opt.invert){r=255-r;g=255-g;b=255-b;}
    rb[i]=clamp255((correctedChannel(r,opt)-128)*contrast+128);
    gb[i]=clamp255((correctedChannel(g,opt)-128)*contrast+128);
    bb[i]=clamp255((correctedChannel(b,opt)-128)*contrast+128);
    solidInk[i]=solidPaletteIndex(rb[i],gb[i],bb[i],E6_FS_OUT_PALETTE);
  }
  for(let y=0;y<h;y++){
    for(let x=0;x<w;x++){
      const idx=y*w+x,p=idx*4;
      const r=clamp255(rb[idx]),g=clamp255(gb[idx]),b=clamp255(bb[idx]);
      const forced=solidInk[idx];
      const c=forced>=0?forced:nearestE6FsColor(r,g,b);
      const out=E6_FS_OUT_PALETTE[c];
      d[p]=out[0];d[p+1]=out[1];d[p+2]=out[2];d[p+3]=255;
      if(forced>=0||strength<=0.001) continue;
      const near=E6_FS_NEAR_PALETTE[c];
      const er=(r-near[0])*strength,eg=(g-near[1])*strength,eb=(b-near[2])*strength;
      const add=(ni,wgt)=>{rb[ni]+=er*wgt/16;gb[ni]+=eg*wgt/16;bb[ni]+=eb*wgt/16;};
      if(x+1<w)add(idx+1,7);
      if(y+1<h){
        if(x>0)add(idx+w-1,3);
        add(idx+w,5);
        if(x+1<w)add(idx+w+1,1);
      }
    }
  }
  ctx.putImageData(im,0,0);
}

const INKS={bw:['black','white'],bwr:['black','white','red'],bwy:['black','white','yellow'],bwry:['black','white','red','yellow'],e6:['black','white','red','yellow','blue','green'],e7:['black','white','red','yellow','blue','green','orange']};
const INK_RGB={black:[0,0,0],white:[255,255,255],red:[192,57,43],yellow:[210,165,24]};
// Opaque RGB triples identify the native ID37 PNG indices, family*16 + level.
// Values come from paired mirrored L04 patches, normalized to paper black/white.
const JD37_TONE16_RGB=[
  [232,232,232],[225,225,227],[206,208,210],[178,181,185],[162,167,169],[147,153,158],[136,143,149],[124,131,136],
  [111,118,124],[104,110,117],[104,111,117],[91,95,102],[87,91,98],[80,84,90],[75,79,86],[72,75,81],
  [32,32,32],[39,33,33],[53,40,40],[78,56,55],[102,68,67],[127,79,78],[153,91,89],[176,106,102],
  [195,134,122],[204,143,130],[211,154,140],[225,167,149],[232,175,157],[236,178,157],[241,180,158],[243,184,163],
  [144,33,33],[158,36,32],[162,41,30],[175,45,26],[184,48,19],[192,52,12],[199,56,6],[207,65,11],
  [214,72,7],[220,76,6],[223,81,10],[232,94,19],[238,105,24],[241,111,32],[246,116,36],[246,124,41],
  [255,188,2],[255,185,0],[255,175,0],[230,157,0],[211,144,0],[190,128,0],[172,116,0],[144,102,2],
  [119,90,5],[106,80,13],[105,85,7],[80,66,23],[79,69,21],[70,64,36],[61,54,39],[64,59,50]
];
const JD37_TONE16_MATCH=[0,1,2,3,4,5,6,7,8,9,11,13,15,16,18,19,20,21,22,23,24,25,26,27,28,31,32,33,34,35,37,39,41,43,44,46,47,48,50,51,52,53,54,55,56,57,59,61,62];
const JD37_TONE16_INKS=JD37_TONE16_MATCH.map((code,index)=>({code,index,coords:detailCoordinates(...JD37_TONE16_RGB[code])}));
const JD37_TONE16_NEUTRALS=JD37_TONE16_INKS.filter(ink=>ink.code<=16);
function supportsJd37Tone16(p){
  return p?.jd37Tone16===true&&p.id===37&&p.profileId==='jd79668-v1'&&p.family==='bwry'&&p.width===400&&p.height===300;
}
// Restrict pair searches to measured neighbours on this L04. Costs are in
// paper-relative luma and opposing color axes (detailCoordinates), not codes.
// Build on demand: other panels and the solid-tone path don't need this table.
let jd37PairTable;
function jd37Pairs(){
  if(jd37PairTable)return jd37PairTable;
  jd37PairTable=JD37_TONE16_INKS.map(ink=>{
    const [y,u,v]=ink.coords,pairs=[];
    for(const other of JD37_TONE16_INKS){
      if(other===ink)continue;
      const dy=other.coords[0]-y,du=other.coords[1]-u,dv=other.coords[2]-v;
      const luma2=dy*dy,chroma2=du*du+dv*dv;
      if(Math.abs(dy)>45||chroma2>97*97)continue;
      pairs.push({code:other.code,dy,du,dv,luma2,chroma2,
        grain:.045+.19*chroma2/4096+.075*luma2/625,contrast:luma2+.04*chroma2});
    }
    return pairs;
  });
  return jd37PairTable;
}
function jd37Blend(ink,y,u,v,neutral,amount,rank,lightWeight){
  const dy=y-ink.coords[0];
  if(neutral){
    // Measured white-to-black ladder, ending at the held factory black.
    // Across a large shadow gap confine dots to a narrow band at its midpoint.
    const alt=JD37_TONE16_NEUTRALS[ink.index+(dy>0?-1:1)];
    if(!alt)return ink.code;
    const gap=alt.coords[0]-ink.coords[0];
    const width=Math.min(1,.86*amount*Math.min(1,(17/Math.abs(gap))**2.2));
    const mix=.5-(.5-dy/gap)/width;
    return (ink.code<alt.code?rank:1-rank)<mix?alt.code:ink.code;
  }
  const du=u-ink.coords[1],dv=v-ink.coords[2],budget=(13*(.6+.5*amount))**2;
  let gain=0,mix=0,code=ink.code;
  for(const alt of jd37Pairs()[ink.index]){
    const length2=lightWeight*alt.luma2+alt.chroma2;
    const dot=lightWeight*dy*alt.dy+du*alt.du+dv*alt.dv;
    if(dot<=0)continue;
    // Project onto the pair, minimizing mean color error plus a penalty
    // for local variance. Suppress isolated, high-contrast minority dots.
    const penalty=Math.min(.82,alt.grain*(1.4-.65*amount));
    const slope=dot-.5*penalty*length2;
    if(slope<=0)continue;
    const t=Math.min(.5,slope/((1-penalty)*length2));
    const coverage=t*Math.min(1,budget/alt.contrast);
    if(slope*coverage>gain){
      gain=slope*coverage;mix=coverage;code=alt.code;
    }
  }
  // A consistent threshold direction avoids a discontinuity when the two
  // endpoints exchange roles. Fade out specks below 2.6% color coverage.
  const threshold=ink.code<code?rank:1-rank;
  return threshold<Math.max(0,mix-.026)/.948*Math.min(1,amount)?code:ink.code;
}
function jd37SurfaceWeight(src,p,stride){
  // Always inspect the input, never the dots already written to this row.
  const col=p%stride;
  let edge=0;
  for(let i=p;i<p+3;i++){
    const v=src[i];
    if(col)edge=Math.max(edge,Math.abs(v-src[i-4]));
    if(col+4<stride)edge=Math.max(edge,Math.abs(v-src[i+4]));
    if(p>=stride)edge=Math.max(edge,Math.abs(v-src[i-stride]));
    if(p+stride<src.length)edge=Math.max(edge,Math.abs(v-src[i+stride]));
  }
  return 1-smoothUnit((edge-18)/64);
}
// A portrait uses the gray ladder for structure. Select a pigment family at
// the target brightness, then interpolate only between adjacent measured levels
// of that family. Dark hair and light fabric should not be made of red dots.
function jd37Portrait(im,opt){
  const {width:w,height:h,data:d}=im, stride=w+1;
  const rank=fineMonoMask(.82), level=opt.dither/80, blend=Math.min(level,1);
  const ladders=[
    [16,15,13,11,9,8,7,6,5,4,3,2,1,0],
    [16,18,19,20,21,22,23,24,25,26,27,28,31],
    [62,61,59,57,56,55,54,53,52,51,50,48],
    [32,33,34,35,37,39,41,43,44,46,47]
  ];
  const lum=JD37_TONE16_RGB.map(([r,g,b])=>.299*r+.587*g+.114*b);
  const light=new Float32Array(w*h), integral=new Float64Array(stride*(h+1));
  // The toe lift makes near-black strands reachable above the large gap
  // between the held black and the first reflected shade.
  for(let y=0,i=0;y<h;y++){
    let sum=0;
    for(let x=0;x<w;x++,i++){
      const p=4*i,raw=(.299*d[p]+.587*d[p+1]+.114*d[p+2])/255;
      const lift=blend*(.31+.26*(1-smoothUnit((raw-.02)/.32)))+.004*opt.shadows;
      light[i]=255*(raw+(Math.sqrt(raw)-raw)*lift);
      sum+=light[i];
      integral[(y+1)*stride+x+1]=sum+integral[y*stride+x+1];
    }
  }
  function mean(x,y,radius,table=integral){
    const x0=Math.max(0,x-radius),x1=Math.min(w,x+radius+1);
    const y0=Math.max(0,y-radius)*stride,y1=Math.min(h,y+radius+1)*stride;
    return (table[y1+x1]-table[y1+x0]-table[y0+x1]+table[y0+x0])*stride/((x1-x0)*(y1-y0));
  }
  // Mean clipped high-frequency energy in a 9x9 neighbourhood. A smooth
  // luminance ramp needs different treatment from fabric, lashes or hair.
  const high=new Float64Array(integral.length);
  for(let y=0,i=0;y<h;y++){
    let sum=0;
    for(let x=0;x<w;x++,i++){
      sum+=Math.min(12,Math.abs(light[i]-mean(x,y,1)));
      high[(y+1)*stride+x+1]=sum+high[y*stride+x+1];
    }
  }
  // Reuse the bracket and both color differences for all four ladders.
  const bands=ladders.map(()=>({}));
  function bracket(row,band,l){
    let j=0;
    while(j<row.length-1&&lum[row[j]]<l)j++;
    const lo=row[Math.max(0,j-1)],hi=row[j],gap=lum[hi]-lum[lo];
    const t=gap>0?Math.min(1,(l-lum[lo])/gap):0;
    band.upper=j;band.lo=lo;band.hi=hi;band.gap=gap;band.t=t;
    const a=JD37_TONE16_RGB[lo],b=JD37_TONE16_RGB[hi];
    band.rg=(a[0]-a[1])*(1-t)+(b[0]-b[1])*t;
    band.gb=(a[1]-a[2])*(1-t)+(b[1]-b[2])*t;
  }
  // Spread part of the coverage at a gray boundary onto BOTH neighbours.
  // Even exactly at a native shade this avoids solid islands separated by
  // bands of dots. Moving the same luminance mass up and down preserves
  // the target mean even though measured ink spacings are non-uniform.
  function softGray(band,position,width,amount,threshold){
    const row=ladders[0],center=band.upper-(position<.5?1:0);
    const lo=row[center-1],mid=row[center],hi=row[center+1];
    if(lo===undefined||hi===undefined||position<0||position>1){
      return position>.5+width*(threshold-.5)?band.hi:band.lo;
    }
    const left=lum[mid]-lum[lo],right=lum[hi]-lum[mid];
    const travel=Math.min(position,1-position);
    const mass=amount*(.5-travel)**2*left*right/(left+right)*
      Math.min(1,(18/Math.max(left,right))**2);
    const bias=Math.max(0,.5-(.5-travel)/width);
    if(threshold<(position>=.5?bias:0)+mass/left)return lo;
    if(threshold>1-(position<.5?bias:0)-mass/right)return hi;
    return mid;
  }
  const [gray,pink,gold]=bands;
  // Diffuse only the luminance left over within the selected ink family.
  // Two scanlines suffice. Suppress propagation across brightness boundaries.
  const errors=[new Float32Array(w+2),new Float32Array(w+2)];
  function share(row,col,i,next,error){
    if(col>=0&&col<w&&next<light.length)
      row[col+1]+=error*Math.max(0,1-Math.abs(light[i]-light[next])/17);
  }
  for(let y=0;y<h;y++){
    const dir=y&1?-1:1,here=errors[y&1],below=errors[1-(y&1)];
    below.fill(0);
    for(let j=0;j<w;j++){
      const x=dir===1?j:w-1-j,i=y*w+x;
      const p=4*i,small=mean(x,y,1),mid=mean(x,y,5),large=mean(x,y,15);
      const detail=light[i]-small;
      const rg=(d[p]-d[p+1])*.784*opt.saturation/100,gb=(d[p+1]-d[p+2])*.784*opt.saturation/100;
      const texture=smoothUnit((mean(x,y,4,high)-.5)/1.9);
      // Preserve saturated and pink tones as well as dark structures. This is
      // a local texture / chroma mask, independent of face position and rotation.
      const keepTone=Math.max(smoothUnit((rg-.84*gb-5)/10),smoothUnit((gb-35)/21));
      const flat=opt.grainSuppression/100*(1-texture)*(1-keepTone)*smoothUnit((light[i]-63)/43);
      const contrast=detail*smoothUnit(Math.abs(detail)/3)+.48*(small-mid)+.18*(mid-large);
      const boost=Math.max(-32,Math.min(32,(1.15*blend+.012*opt.sharp)*contrast));
      const base=(light[i]-128)*(1+.07*blend)+128+3*blend;
      const smooth=.7*(small-light[i])+.21*(mid-small);
      const l=32+200/255*clamp255(base+boost*(1-flat)+smooth*flat);
      for(let k=0;k<4;k++)bracket(ladders[k],bands[k],l);
      const chroma=smoothUnit((Math.max(rg,gb)-5)/16)*smoothUnit((rg+gb+3)/16);
      const midtone=smoothUnit((l-44)/32)*smoothUnit((228-l)/27);
      // Solve for the pink and gold fractions in the measured chroma plane.
      // A small warm-light correction keeps a beige wall distinct from skin.
      const u=(rg-.20*gb)*.78-gray.rg,v=gb*.78-gray.gb;
      const a=pink.rg-gray.rg,b=pink.gb-gray.gb,e=gold.rg-gray.rg,f=gold.gb-gray.gb;
      const det=Math.max(1,a*f-b*e);
      let t=1.26*Math.max(0,(u*f-v*e)/det);
      let z=.43*smoothUnit((gb-4)/24)*Math.max(0,(a*v-b*u)/det);
      const coverage=chroma*midtone/Math.max(1,t+z);
      t*=coverage;z*=coverage;
      t+=.36*(smoothUnit(t)-t);
      z=Math.min(1-t,Math.max(0,(z-.055)/.945));
      const red=smoothUnit((rg-56)/33)*smoothUnit((155-l)/32);
      // A regular dispersed color screen reduces clumping. The separate,
      // rotated gray threshold keeps tiny facial features from sharing its grid.
      const phase=.5+blend*(1-flat*0.95)*((FOUR_COLOR_BAYER8[x&7][y&7]+2)/256-.5);
      const k=phase<red?3:phase<red+t*(1-red)?1:phase>1-z*(1-red)?2:0;
      const band=bands[k];
      const threshold=(rank[((31+x)&63)*64+((23-y)&63)]+.5)/4096;
      const shield=(1-texture)*smoothUnit((light[i]-15)/40);
      const gap=band.gap||1;
      const regain=blend*shield*(.10+0.18*flat)*Math.min(1,(22/gap)**1.6);
      const baseWidth=.82*(k ? .58 : 1)*Math.min(1,(18/gap)**2);
      const scale=Math.min(1,level*(baseWidth*(1-flat)+flat*Math.min(1,18/gap)));
      const carry=regain*here[x+1];
      const position=band.t+carry/gap;
      const code=k===0&&flat>0&&band.gap>0
        ?softGray(band,position,scale,flat*blend*.35,threshold)
        :(position>.5+scale*(threshold-.5)?band.hi:band.lo);
      if(band.gap>0&&regain>0){
        const residual=band.t*gap+carry-(lum[code]-lum[band.lo]);
        const err=Math.max(-14,Math.min(14,residual))*Math.sqrt(regain)/16;
        share(here,x+dir,i,i+dir,7*err);
        share(below,x-dir,i,i+w-dir,3*err);
        share(below,x,i,i+w,5*err);
        share(below,x+dir,i,i+w+dir,err);
      }
      const ink=JD37_TONE16_RGB[code];
      d[p]=ink[0];d[p+1]=ink[1];d[p+2]=ink[2];
    }
  }
  return im;
}
// Optional portrait backdrop. Find *large*, smooth regions connected to
// the edge of the photo. No coordinates specific to a subject or an upload.
// The result is a mask, never a blur applied to the quantized foreground.
function jd37Backdrop(d,w,h){
  const count=w*h;
  const mask=new Uint8Array(count), queue=new Int32Array(count);
  const light=new Float32Array(count),energy=new Float32Array(count);
  for(let i=0;i<count;i++){
    const p=4*i;
    light[i]=.299*d[p]+.587*d[p+1]+.114*d[p+2];
  }
  for(let y=1;y<h-1;y++)for(let x=1;x<w-1;x++){
    const i=y*w+x;
    energy[i]=Math.min(12,Math.abs(light[i]-.25*(light[i-w]+light[i+w]+light[i-1]+light[i+1])));
  }
  // Mark protected texture, near-black hair, white padding and warm edges.
  // Clip single outliers so they cannot turn into rings around smooth walls.
  const protectedPixel=2, visited=3;
  for(let y=0;y<h;y++)for(let x=0;x<w;x++){
    const i=y*w+x,p=4*i,r=d[p],g=d[p+1],b=d[p+2],l=(r+2*g+b)/4;
    let sum=0,n=0;
    for(let yy=Math.max(1,y-2);yy<=Math.min(h-2,y+2);yy++)
      for(let xx=Math.max(1,x-2);xx<=Math.min(w-2,x+2);xx++){sum+=energy[yy*w+xx];n++;}
    if(sum>1.25*n||l<41||l>244||Math.max(r,g,b)-Math.min(r,g,b)>115||
       (r-b>15&&r-g-.8*(g-b)>17))mask[i]=protectedPixel;
  }
  let end=0,covered=0;
  function visit(i,from){
    if(mask[i])return;
    const p=4*i,q=4*from;
    if(Math.max(Math.abs(d[p]-d[q]),Math.abs(d[p+1]-d[q+1]),Math.abs(d[p+2]-d[q+2]))>12)return;
    mask[i]=visited;
    queue[end++]=i;
  }
  function grow(seed){
    if(mask[seed])return;
    end=0;visit(seed,seed);
    for(let start=0;start<end;start++){
      const i=queue[start],x=i%w;
      if(x>0)visit(i-1,i);
      if(x<w-1)visit(i+1,i);
      if(i>=w)visit(i-w,i);
      if(i<count-w)visit(i+w,i);
    }
    // Small border fragments often belong to sleeves or straps.
    if(end<count*.025)return;
    covered+=end;
    for(let i=0;i<end;i++)mask[queue[i]]=1;
  }
  for(let x=0;x<w;x++){grow(x);grow(count-w+x);}
  for(let y=1;y<h-1;y++){grow(y*w);grow(y*w+w-1);}
  // Decline a mask with no substantial foreground (e.g. a moon surface).
  if(!covered||covered>count*.90)return null;
  // Close the thin unprocessed fringe without crossing a strong contour.
  const prior=new Uint8Array(count),offsets=[-1,1,-w,w];
  for(let step=0;step<2;step++){
    prior.set(mask);
    for(let y=1;y<h-1;y++)for(let x=1;x<w-1;x++){
      const i=y*w+x;
      if(prior[i]===1||light[i]<39)continue;
      for(const offset of offsets){
        if(prior[i+offset]===1&&Math.abs(light[i]-light[i+offset])<9){
          mask[i]=1;break;
        }
      }
    }
  }
  return mask;
}
function jd37Tone16Photo(im,params){
  const opt=tuning({grainSuppression:100,...params},'tone16'), d=im.data;
  const adjusted=new Float32Array(256);
  for(let v=0;v<256;v++){
    const gamma=correctedChannel(v,{brightness:opt.brightness,gamma:opt.gamma/100});
    adjusted[v]=clamp255((gamma-128)*opt.contrast/100+128);
  }
  for(let i=0;i<d.length;i+=4){
    const alpha=d[i+3]/255;
    for(let c=0;c<3;c++)d[i+c]=adjusted[Math.round(d[i+c]*alpha+255*(1-alpha))];
    d[i+3]=255;
  }
  if(params.dotPattern==='portrait16'&&opt.dither>0){
    const mask=params.cleanBackdrop===true?jd37Backdrop(d,im.width,im.height):null;
    jd37Portrait(im,opt);
    if(mask){
      const gray=JD37_TONE16_RGB[3];
      for(let i=0;i<mask.length;i++)if(mask[i]===1){
        d[4*i]=gray[0];d[4*i+1]=gray[1];d[4*i+2]=gray[2];
      }
    }
    return im;
  }
  applySharpen(d,im.width,im.height,opt.sharp/100);
  const chroma=200/255*opt.saturation/100;
  const strength=params.dotPattern==='adaptive16'?opt.dither/100:0;
  const rank=strength>0?fineMonoMask(.82):null;
  const source=rank?new Uint8ClampedArray(d):null, stride=im.width*4;
  const adjustment=Math.min(strength/.8,1),lightWeight=1+2.4*adjustment;
  for(let i=0;i<d.length;i+=4){
    const [light,a,b]=detailCoordinates(d[i],d[i+1],d[i+2]);
    const relative=light/255;
    const y=32+200*(relative+opt.shadows/100*relative*(1-relative)**2);
    // Saturated red-to-yellow ramps otherwise cross into the pink family.
    // Gate the correction by both absolute and relative chroma to spare skin.
    const hot=rank?smoothUnit(((b+.5*a)*chroma-72)/16)*
      smoothUnit(((d[i]-d[i+2])/Math.max(1,d[i])-.67)/.15)*smoothUnit((a*chroma+4)/18):0;
    const gain=1+.48*hot*adjustment;
    const u=a*chroma*gain,v=b*chroma*gain;
    const neutral=Math.max(Math.abs(u),Math.abs(v))<12 || (v<0&&u<=-v);
    let best,min=Infinity;
    for(const ink of (neutral?JD37_TONE16_NEUTRALS:JD37_TONE16_INKS)){
      const [l,rg,yb]=ink.coords;
      const error=lightWeight*(l-y)**2+(neutral?0:(rg-u)**2+(yb-v)**2);
      if(error<min){min=error;best=ink;}
    }
    let code=best.code;
    if(rank&&min>.25){
      const amount=strength*jd37SurfaceWeight(source,i,stride);
      if(amount>0){
        const x=(i>>2)%im.width,row=Math.floor(i/stride);
        const threshold=(rank[(row&63)*64+(x&63)]+.5)/rank.length;
        code=jd37Blend(best,y,u,v,neutral,amount,threshold,lightWeight);
      }
    }
    const [r,g,blue]=JD37_TONE16_RGB[code];
    d[i]=r;d[i+1]=g;d[i+2]=blue;
  }
  return im;
}
function profileFromStatus(status){
  const s=status||{},p=s.image_profile,types=INKS[p?.color_type];
  if(!Number.isInteger(s.panel)||s.panel<0||!Number.isInteger(s.panel_width)||!Number.isInteger(s.panel_height)||s.panel_width<1||s.panel_height<1||s.panel_width*s.panel_height>2000000||!types||JSON.stringify(p.inks)!==JSON.stringify(types))return null;
  const special=MSP_PANEL_PROFILES[s.panel];
  const legacy55=s.panel===55&&p.id==='e6-p730010-compat-v1'&&p.color_type==='e6';
  const expected=legacy55?p.id:special?.[0]||(p.color_type==='bw'?'mono-v1':p.color_type==='bwr'||p.color_type==='bwy'?'coverage-three-v1':'coverage-four-v1');
  if(p.id!==expected||special&&!legacy55&&p.color_type!==special[1]||['e6','e7'].includes(p.color_type)&&!special&&!legacy55)return null;
  if(s.panel===58&&(s.panel_width!==600||s.panel_height!==448))return null;
  const profile={id:s.panel,width:s.panel_width,height:s.panel_height,family:p.color_type,profileId:p.id,inks:[...p.inks],name:String(s.panel_name||'')};
  if(s.panel===37&&profile.width===400&&profile.height===300&&p.jd37_tone16===true)profile.jd37Tone16=true;
  if(s.panel===26 && profile.family==='bw' && profile.width===400 && profile.height===300 && p.photo_gray_levels===16)profile.gray16=true;
  if(s.panel===61 && profile.family==='bw' && profile.width===648 && profile.height===480 && p.photo_gray_levels===16 && p.photo_gray_version===2)profile.gray16=true;
  if(profile.gray16&&s.panel===61&&p.photo_low_grain===true)profile.hinkPortrait=true;
  if((s.panel===0||s.panel===36)&&profile.family==='bwr'&&profile.width===400&&profile.height===300&&p.bwr_photo_version===2){
    profile.bwrPhotoV2=true;
    profile.bwrPhotoV1=p.bwr_photo_v1===true;
  }
  return profile;
}
function profileDefaults(profile,mode){
  const p=defaults(mode);
  if(mode==='tone16'&&supportsJd37Tone16(profile))return {...p,dotPattern:'soft',dither:80,grainSuppression:100};
  if(mode==='mono'&&profile.id===37)p.dotPattern='fine';
  if(mode==='color'&&[54,55,58].includes(profile.id))p.el073Algorithm='q4';
  if(mode==='color'&&profile.id===34)p.neutralProtection=35;
  if(mode==='color'&&profile.id===52)p.grainSuppression=70;
  if(mode==='color'&&profile.family==='bwry')p.dotPattern='hybrid';
  else if(mode==='color'&&![34,37].includes(profile.id))p.dotPattern='regular';
  return p;
}
function profilePalette(profile){
  if(profile.family==='e7')return AC073_PALETTE.map(c=>[...c]);
  if(profile.family==='e6')return [[0,0,0],[255,255,255],[196,36,28],[255,232,0],[20,80,185],[40,150,90]];
  return profile.inks.map(k=>INK_RGB[k]);
}
// ID26 v3, mirrored uniform patches photographed on 2026-11-26. Values are
// JPEG luminance units, averaged across both rows after local paper correction.
const ID26_PAPER_LUMA=[71,71,71,74,77,79,83,91,94,97,109,119,134,141,145,150];
const ID26_PAPER_GRAIN=[3,3.5,3.2,4.5,4.5,4.5,4.6,5,5.9,6.3,6.3,5.6,3.5,3,2.4,2.2];
const ID26_PHOTO_CODES=Uint8Array.from({length:256},(_,value)=>{
  if(value===0)return 0;
  if(value===255)return 15;
  const target=ID26_PAPER_LUMA[0]+value/255*(ID26_PAPER_LUMA[15]-ID26_PAPER_LUMA[0]);
  let best=0,minimum=Infinity;
  for(let code=0;code<16;code++){
    // Near a tone boundary, prefer the quieter of two equally close patches.
    const error=(target-ID26_PAPER_LUMA[code])**2+.30*ID26_PAPER_GRAIN[code]**2;
    if(error<minimum){minimum=error;best=code;}
  }
  return best;
});
function quantizeId26Photo(im,rgb){
  const {width,height,data}=im;
  const luma=Uint8Array.from({length:width*height},(_,i)=>REFERENCE_LINEAR_TO_SRGB[Math.round(rgb[3*i]*4095)]);
  for(let i=0;i<luma.length;i++){
    const center=luma[i],x=i%width;
    let value=center;
    if(center>0&&center<255&&x>0&&x<width-1&&i>=width&&i<luma.length-width){
      // Smooth small fluctuations before choosing a code. Preserve high
      // contrast edges, plain fields and the endpoints of text and highlights.
      let sum=4*center,weight=4;
      for(let dy=-1;dy<=1;dy++)for(let dx=-1;dx<=1;dx++){
        if(dx===0&&dy===0)continue;
        const v=luma[i+dy*width+dx],w=Math.max(0,1-Math.abs(v-center)/12);
        sum+=w*v;weight+=w;
      }
      value=Math.round(sum/weight);
    }
    const shade=17*ID26_PHOTO_CODES[value],off=4*i;
    data[off]=data[off+1]=data[off+2]=shade;data[off+3]=255;
  }
  return im;
}
function isId26Paper(profile,mode){
  return mode==='gray16'&&profile?.id===26&&profile.gray16&&profile.family==='bw'&&profile.width===400&&profile.height===300;
}
// ID61 V2 reference from the photographed flat card (2026-11-25).
// Strip medians scaled to the large black/white anchors; grain amplitudes
// interpolated between the six large uniform patches, in JPEG luminance units.
const A51_PAPER_LUMA=[45,53,58,62,68,75,79,95,105,113,122,131,141,151,166,172];
const A51_PAPER_GRAIN=[0,2,4,6,8,10.5,10.4,10.3,10.3,9.6,7.8,6.2,4.7,3.1,1.6,0];
const A51_PORTRAIT_LUMA=[45,50,50,69,75,75,87,99,99,114,114,127,137,144,168,172];
const A51_PORTRAIT_GRAIN=[0,1.5,1.5,2.6,4.4,4.4,5.3,7,7,6.3,6.3,4.2,3.5,2.4,1,0];
function isA51Paper(profile,mode){
  return profile?.id===61&&profile.gray16&&profile.family==='bw'&&profile.width===648&&profile.height===480&&
    (mode==='gray16'||(mode==='hinkPortrait'&&profile.hinkPortrait));
}
// HINK-E042A48-A1, ID0 sample (2026-11-26). Nibble order is white to
// solid black, then white to solid red. V1 uses the photographed card and
// flat cartoon regions; V2 uses the solid swatches of the photographed card.
const HINK_A48_V1_PAPER=[
  [216,215,211],[116,112,116],[68,68,67],[55,53,55],[44,45,43],[43,42,40],[35,36,33],[26,26,26],
  [216,215,211],[207,194,196],[194,190,188],[165,138,135],[188,177,177],[180,144,148],[178,118,122],[122,42,35],
];
const HINK_A48_V2_PAPER=[
  [216,215,211],[159,155,160],[153,148,154],[138,134,142],[115,113,120],[95,93,102],[59,62,67],[38,38,40],
  [216,215,211],[208,178,181],[202,163,168],[196,148,156],[187,119,132],[171,81,88],[153,50,50],[119,36,32],
];
function appearancePalette(profile,params,mode){
  if(profile?.id===0&&profile.family==='bwr'&&profile.width===400&&profile.height===300){
    if(mode==='bwrV1'&&profile.bwrPhotoV1)return HINK_A48_V1_PAPER.map(rgb=>rgb.slice());
    if(mode==='bwrV2'&&profile.bwrPhotoV2)return HINK_A48_V2_PAPER.map(rgb=>rgb.slice());
  }
  if(isId26Paper(profile,mode))return ID26_PAPER_LUMA.map(v=>[v,v,v]);
  if(isA51Paper(profile,mode))return (mode==='hinkPortrait'?A51_PORTRAIT_LUMA:A51_PAPER_LUMA).map(v=>[v,v,v]);
  if(ac057SpecMatch(profile,params))return AC057_OPTICAL_RGB.map(c=>[...c]);
  if(ac073SpecMatch(profile,params))return AC073_OPTICAL_RGB.map(c=>[...c]);
  return profile?.id===52&&profile.family==='bwry'?HUAWEI_A11_APPEARANCE_PALETTE:null;
}
function appearancePreview(im,profile,params,mode){
  const colors=appearancePalette(profile,params,mode);
  if(!colors)return null;
  if(!im||im.width!==profile.width||im.height!==profile.height||im.data?.length!==im.width*im.height*4)throw Error('Invalid preview image');
  const data=new Uint8ClampedArray(im.data);
  const id26=isId26Paper(profile,mode);
  if(id26||isA51Paper(profile,mode)){
    // Stable paper-space texture; immediate neighbours in the photographed
    // code-8 patch were correlated (~0.3). Only the appearance canvas uses it.
    const previous=new Float32Array(im.width);
    const grain=id26?ID26_PAPER_GRAIN:mode==='hinkPortrait'?A51_PORTRAIT_GRAIN:A51_PAPER_GRAIN;
    let state=0x61a51;
    for(let y=0;y<im.height;y++){
      let left=0;
      for(let x=0;x<im.width;x++){
        state^=state<<13;state^=state>>>17;state^=state<<5;
        const noise=((state>>>16)+(state&65535))/65535-1;
        const i=4*(y*im.width+x),code=Math.round(data[i]/17);
        const luma=colors[code][0]+grain[code]*2.34*(noise+.4*(left+previous[x]));
        data[i]=data[i+1]=data[i+2]=luma;
        left=previous[x]=noise;
      }
    }
    return {width:im.width,height:im.height,data};
  }
  const native=(mode==='bwrV1'||mode==='bwrV2')?BWR42_COLORS:profilePalette(profile);
  const lookup=new Map(native.map((c,i)=>[((c[0]<<16)|(c[1]<<8)|c[2]),i]));
  for(let i=0;i<data.length;i+=4){
    const ink=lookup.get((data[i]<<16)|(data[i+1]<<8)|data[i+2]);
    if(ink===undefined)continue;
    data[i]=colors[ink][0];data[i+1]=colors[ink][1];data[i+2]=colors[ink][2];
  }
  return {width:im.width,height:im.height,data};
}
// JD37 logical Gray4 values are darkness levels, not factory ink codes.
function jd37Gray4(im){
  const d=im.data;
  for(let i=0;i<d.length;i+=4){
    const y=(0.2126*d[i]+0.7152*d[i+1]+0.0722*d[i+2])*d[i+3]/255+255-d[i+3];
    d[i]=d[i+1]=d[i+2]=85*Math.round(y/85);d[i+3]=255;
  }
  return im;
}
function jd37GrayBytes(im){
  if(im.width!==400||im.height!==300||im.data.length!==480000)throw Error('四灰阶需要 400×300 图像');
  const bytes=new Uint8Array(30000);
  for(let pixel=0;pixel<120000;pixel++){
    const i=pixel*4,v=im.data[i];
    if(v%85 || im.data[i+1]!==v || im.data[i+2]!==v || im.data[i+3]!==255)
      throw Error('图像含非四灰阶像素');
    bytes[pixel>>2]|=(v/85)<<(6-2*(pixel&3));
  }
  return bytes;
}
function processProfile(im,profile,params={}){
  const valid=profile&&profileFromStatus({panel:profile.id,panel_width:profile.width,panel_height:profile.height,image_profile:{id:profile.profileId,color_type:profile.family,inks:profile.inks}});
  if(!valid||im?.width!==profile.width||im?.height!==profile.height||im?.data?.length!==profile.width*profile.height*4)throw Error('Invalid panel image contract');
  const generatedPhoto=params.generatedPreset===JD42_PHOTO_PRESET&&generatedPhotoPreset(profile)===JD42_PHOTO_PRESET;
  if(params.generatedPreset!==undefined&&!generatedPhoto)throw Error('Invalid generated-photo preset');
  if(params.mode==='tone16'){
    if(!supportsJd37Tone16(profile))throw Error('当前屏幕不支持四色原生 16 阶');
    return jd37Tone16Photo(im,params);
  }
  if(params.mode==='gray4'){
    if(profile.id!==37||profile.family!=='bwry'||im.width!==400||im.height!==300)throw Error('四灰阶制版仅支持 ID37');
    return jd37Gray4(im);
  }
  if(params.mode==='gray16'){
    if(profile.gray16&&profile.family==='bw'){
      if(profile.id===61)return gray61Photo(im,params);
      if(profile.id===26)return gray42Photo(im,params,true);
    }
    throw Error('当前屏幕不支持16阶照片');
  }
  if(params.mode==='hinkPortrait'){
    if(!profile.hinkPortrait||profile.id!==61||!profile.gray16||profile.family!=='bw')throw Error('当前屏幕不支持人像低颗粒');
    return gray61Photo(im,params);
  }
  if(params.mode==='bwrV1'||params.mode==='bwrV2'){
    const supported=params.mode==='bwrV1'?profile.bwrPhotoV1:profile.bwrPhotoV2;
    if(!supported||![0,36].includes(profile.id)||profile.family!=='bwr')throw Error('当前屏幕不支持所选三色色阶');
    const codes=bwr42PhotoBytes(im,params);
    for(let i=0;i<codes.length*2;i++){
      const rgb=BWR42_COLORS[(codes[i>>1]>>(i%2?0:4))&15],off=i*4;
      im.data[off]=rgb[0];im.data[off+1]=rgb[1];im.data[off+2]=rgb[2];im.data[off+3]=255;
    }
    return im;
  }
  const mode=['color','mono','text'].includes(params.mode)?params.mode:profile.family==='bw'?'mono':'color';
  if(mode==='color'&&profile.family==='bw')throw Error('Color mode unavailable');
  const p={...profileDefaults(profile,mode),...params,mode,inks:profile.inks,panelId:profile.id};
  if(p.dotPattern==='hybridLift'&&profile.id!==52)p.dotPattern='hybrid';
  if(profile.id!==52&&profile.family!=='e7'&&!generatedPhoto&&!(profile.id===37&&mode==='color'&&['detail4','micro4','paper4'].includes(p.dotPattern)))p.grainSuppression=0;
  if(mode==='color'&&(profile.family==='e6'||profile.family==='e7')){
    const clean=profileTuning(profile,p,mode),opt={...clean,contrast:clean.contrast/100,gamma:clean.gamma/100,dither:clean.dither/100};
    if(profile.family==='e7'&&ac073Native(im,opt))return im;
    if(needsDitherWorker(profile,clean,mode))return ditherEl073OpenDisplay(im,profile,opt);
    applySharpen(im.data,im.width,im.height,clean.sharp/100);
    if([54,55,58].includes(profile.id))return ditherEl073tf1(im,opt,profile.family==='e7');
    ditherPreviewE6SixColor({putImageData:()=>{}},im,opt);
    return im;
  }
  return process(im,p);
}
// Other 4.2-inch trial panels retain their linear reference tones.
function gray42Photo(im,params={},id26Paper=false){
  if(im.width!==400||im.height!==300)throw Error('灰阶试刷需要 400×300 图像');
  return processGrayPhoto(im,params,26,id26Paper,false);
}
function gray42PhotoBytes(im,panelId){
  return packGrayPhoto(gray42Photo(im,{},panelId===26));
}
function gray61Photo(im,params={}){
  if(im.width!==648||im.height!==480||im.data.length!==648*480*4)throw Error('ID61 试刷需要 648×480 图像');
  return processGrayPhoto(im,params,61,false,false);
}
function processGrayPhoto(im,params,panelId,id26Paper,photoLayer){
  const options={...defaults('mono'),...params,mode:'mono',panelId,nativeGray16:true,id26Paper,dotPattern:'soft'};
  return processPixels(im,options,photoLayer);
}
function gray61PhotoBytes(im){
  return packGrayPhoto(gray61Photo(im));
}
function packGrayPhoto(im){
  const {data}=im;
  const pixels=im.width*im.height;
  const packed=new Uint8Array(Math.ceil(pixels/2));
  for(let i=0;i<pixels;i+=2){
    const low=i+1<pixels?data[(i+1)*4]/17:0;
    packed[i>>1]=(data[i*4]/17<<4)|low;
  }
  return packed;
}
// Nibble bit 3 chooses red; bits 0..2 select paper-white through solid ink.
// These nominal colors are for choosing a patch, not a calibration of the glass.
const BWR42_COLORS=Array.from({length:16},(_,code)=>(code&8?INK_RGB.red:INK_RGB.black).map(c=>Math.round(255+(c-255)*(code&7)/7)));
function bwr42PhotoBytes(im,params={}){
  if(im.width!==400||im.height!==300||im.data.length!==400*300*4)throw Error('三色试刷需要 400×300 图像');
  return packBwrPhoto(im,params);
}
function packBwrPhoto(im,params){
  const [rr,rg,rb]=INK_RGB.red.map(c=>255-c);
  const redLength=2*rr*rr+4*rg*rg+rb*rb;
  const {brightness,contrast}=tuning(params);
  const depth=Array.from({length:256},(_,v)=>255-Math.max(0,Math.min(255,(v-128)*contrast/100+128+brightness)));
  const bytes=new Uint8Array(Math.ceil(im.width*im.height/2));
  for(let i=0;i<im.width*im.height;i++){
    const off=i*4,alpha=im.data[off+3]/255;
    const r=depth[im.data[off]]*alpha,g=depth[im.data[off+1]]*alpha,b=depth[im.data[off+2]]*alpha;
    // Choose the nearer continuous ink ramp before rounding to a shade.
    // Otherwise a neutral gray halfway between two steps can turn pink.
    const gray=(2*r+4*g+b)/7;
    const red=Math.min(1,(2*r*rr+4*g*rg+b*rb)/redLength);
    const grayError=2*(r-gray)**2+4*(g-gray)**2+(b-gray)**2;
    const redError=2*(r-red*rr)**2+4*(g-red*rg)**2+(b-red*rb)**2;
    const useRed=redError<grayError;
    const shade=Math.round(7*(useRed?red:gray/255));
    const code=shade|(useRed&&shade?8:0);
    bytes[i>>1]|=code<<(i%2?0:4);
  }
  return bytes;
}

// Kind values are part of the canvas asset format. One packed byte holds two
// consecutive output pixels, high nibble first, with no padding between rows.
function boardPhotoModes(profile){
  if(isId26Paper(profile,'gray16'))
    return [{mode:'gray16',kind:1,label:'16 阶照片'}];
  if(isA51Paper(profile,'gray16')){
    const modes=[{mode:'gray16',kind:2,label:'16 阶照片 V2'}];
    if(profile.hinkPortrait)modes.push({mode:'hinkPortrait',kind:3,label:'人像低颗粒'});
    return modes;
  }
  const modes=[];
  if(profile?.family==='bwr'&&[0,36].includes(profile.id)&&profile.width===400&&profile.height===300){
    if(profile.bwrPhotoV1)modes.push({mode:'bwrV1',kind:4,label:'三色色阶 V1'});
    if(profile.bwrPhotoV2)modes.push({mode:'bwrV2',kind:5,label:'三色色阶 V2'});
  }
  // ID37's 2bpp trial uses a separate diagnostic endpoint. Its ordinary
  // image display pipeline does not accept four-gray photos.
  return modes;
}
function boardPhotoPalette(kind){
  if([1,2,3].includes(kind))return Array.from({length:16},(_,i)=>[i*17,i*17,i*17]);
  if(kind===4||kind===5)return BWR42_COLORS.map(rgb=>rgb.slice());
  throw Error('未知画布色阶格式');
}

// Canvas text, pen strokes and message settings persist these same ink codes.
const inkTones=[
  {value:32,label:'浅灰'}, {value:33,label:'中灰'}, {value:34,label:'深灰'},
  {value:35,label:'浅灰（网点）'}, {value:36,label:'中灰（网点）'}, {value:37,label:'深灰（网点）'},
  {value:38,label:'浅粉'}, {value:39,label:'粉色'}, {value:40,label:'深粉'},
  {value:41,label:'浅粉（网点）'}, {value:42,label:'粉色（网点）'}, {value:43,label:'深粉（网点）'}
];
const neutralToneRgb=[[187,187,187],[136,136,136],[68,68,68]];
const inkDotRank=[0,3,2,1];
function inkToneEffect(profile,color){
  if(!Number.isInteger(color)||color<32||color>43||(color-32)%6>=3)return null;
  const modes=boardPhotoModes(profile);
  return modes.find(e=>e.mode==='bwrV2') || modes.find(e=>e.mode==='gray16'||e.mode==='bwrV1') || null;
}
function inkToneRgb(color,kind=0,x=0,y=0,redInk=null){
  if(!Number.isInteger(color)||color<32||color>43)return null;
  const tone=(color-32)%3;
  const pink=color>=38, bwr=kind===4||kind===5, mono=kind>=1&&kind<=3;
  if((color-32)%6<3){
    if(mono)return neutralToneRgb[tone];
    if(bwr)return BWR42_COLORS[(pink?8:0)+2*(tone+1)];
  }
  // A 2×2 cell prints 1, 2 or 3 ink dots on white. Anchor it to the panel.
  if(inkDotRank[((y&1)<<1)|(x&1)]>tone)return INK_RGB.white;
  if(pink && !mono)return bwr ? BWR42_COLORS[15] : (redInk||INK_RGB.black);
  return INK_RGB.black;
}
function processBoardPhoto(im,profile,mode,params={}){
  const choice=boardPhotoModes(profile).find(item=>item.mode===mode);
  if(!choice)throw Error('当前屏幕不支持所选画布色阶');
  if(!Number.isInteger(im?.width)||!Number.isInteger(im?.height)||
     im.width<1||im.width>profile.width||im.height<1||im.height>profile.height||
     im.data?.length!==im.width*im.height*4)throw Error('画布图片尺寸无效');
  if(choice.kind===4||choice.kind===5)return {kind:choice.kind,codes:packBwrPhoto(im,params)};
  // Sliders can reprocess the same source repeatedly; gray conversion writes
  // to its output image, so leave the caller's source samples intact.
  const output={width:im.width,height:im.height,data:new Uint8ClampedArray(im.data)};
  processGrayPhoto(output,params,profile.id,choice.kind===1,true);
  return {kind:choice.kind,codes:packGrayPhoto(output)};
}

// Firmware reads private PNG ancillary chunk msPG immediately after IHDR.
// Payload is (profile, version); each suffix below is its CRC32 including type.
const PHOTO_PNG_TAGS={
  2:[2,2,0xd9,0x3a,0xb0,0x71],
  3:[2,3,0xae,0x3d,0x80,0xe7],
  4:[1,1,0x6b,0x1e,0xb2,0x08],
  5:[1,2,0xf2,0x17,0xe3,0xb2]
};
function markPhotoPng(blob,profile,mode){
  if(!['tone16','bwrV1','bwrV2','gray16','hinkPortrait','gray4'].includes(mode))return blob;
  let tag;
  if(mode==='tone16'){
    if(!supportsJd37Tone16(profile))throw Error('当前屏幕不支持四色原生 16 阶');
    tag=[3,1,0x59,0x28,0xd0,0x8a];
  }else{
    const choice=boardPhotoModes(profile).find(item=>item.mode===mode);
    if(!choice)throw Error('当前屏幕不支持所选 PNG 色阶');
    tag=PHOTO_PNG_TAGS[choice.kind];
  }
  if(!tag)return blob; // ID26 detects exact neutral multiples of 17 directly.
  const chunk=Uint8Array.of(0,0,0,2,109,115,80,71,...tag);
  return new Blob([blob.slice(0,33),chunk,blob.slice(33)],{type:'image/png'});
}
function generatedPhotoPreset(profile){
  if(profile?.gray16===true&&profile.id===26&&profile.width===400&&profile.height===300&&profile.family==='bw'&&profile.profileId==='mono-v1')return ID26_PHOTO_PRESET;
  if(isA51Paper(profile,'gray16')&&profile.profileId==='mono-v1')return A51_PHOTO_PRESET;
  if(profile?.bwrPhotoV2&&profile.profileId==='coverage-three-v1'&&boardPhotoModes(profile).some(effect=>effect.mode==='bwrV2'))return BWR42_PHOTO_PRESET;
  return profile?.id===37&&profile.width===400&&profile.height===300&&profile.family==='bwry'&&profile.profileId==='jd79668-v1'?JD42_PHOTO_PRESET:null;
}
function generatedPhotoTuning(profile){
  switch(generatedPhotoPreset(profile)){
    case ID26_PHOTO_PRESET:case A51_PHOTO_PRESET:return {mode:'gray16'};
    case BWR42_PHOTO_PRESET:return {mode:'bwrV2'};
    case JD42_PHOTO_PRESET:return {...JD42_PHOTO_TUNING};
    default:return null;
  }
}
function processGeneratedPhoto(im,profile){return processProfile(im,profile,generatedPhotoTuning(profile)||{});}
const api={jd37GrayBytes,jd37ScenePreset,jd37SceneName,process,processProfile,processGeneratedPhoto,generatedPhotoPreset,generatedPhotoTuning,profileFromStatus,profileDefaults,profileTuning,needsDitherWorker,el073Preset,el073PresetName,profilePalette,appearancePalette,appearancePreview,algorithmRevision,defaults,tuning,composition,crop,linear:jd75Linear,palette:JD75_COLOR_PALETTE,deltaE2000:(a,b)=>Math.sqrt(deltaE2000Squared(a,b))};
api.gray42PhotoBytes=gray42PhotoBytes;
api.gray61PhotoBytes=gray61PhotoBytes;
api.bwr42PhotoBytes=bwr42PhotoBytes;
api.bwr42PhotoPalette=()=>BWR42_COLORS.map(c=>c.slice());
api.boardPhotoModes=boardPhotoModes;
api.boardPhotoPalette=boardPhotoPalette;
api.inkTones=inkTones;
api.inkToneEffect=inkToneEffect;
api.inkToneRgb=inkToneRgb;
api.processBoardPhoto=processBoardPhoto;
api.markPhotoPng=markPhotoPng;
api.jd37Tone16Palette=()=>JD37_TONE16_RGB.map(color=>color.slice());
scope.ImageProcessor=api;
if(typeof module!=='undefined'&&module.exports)module.exports=api;
if(typeof document==='undefined'&&typeof scope.postMessage==='function'){
  scope.onmessage=event=>{
    const job=event.data;
    try{
      if(needsDitherWorker(job.profile,job.params,job.mode)&&!scope.OpenDisplayDither){
        try{scope.importScripts('/opendisplay_dither.js');}
        catch(e){throw Error('开源算法加载失败，请重试或选择标准 Q4');}
      }
      const input={width:job.width,height:job.height,data:new Uint8ClampedArray(job.buffer)};
      const im=job.profile?processProfile(input,job.profile,{...job.params,mode:job.mode}):process(input,job.options);
      scope.postMessage({epoch:job.epoch,revision:job.revision,panel:job.panel,profileId:job.profileId,algorithmRevision:algorithmRevision(job.profile,job.params,job.mode),width:im.width,height:im.height,buffer:im.data.buffer},[im.data.buffer]);
    }catch(error){scope.postMessage({epoch:job.epoch,revision:job.revision,panel:job.panel,profileId:job.profileId,error:String(error.message||error)});}
  };
}
})(typeof self!=='undefined'?self:globalThis);
