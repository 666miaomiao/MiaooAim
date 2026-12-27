const {parentPort,workerData}=require('node:worker_threads');
const {performance}=require('node:perf_hooks');
const crypto=require('node:crypto');
const {pathToFileURL}=require('node:url');
global.fetch=()=>{throw Error('Network is disabled in the color lab worker');};
const memories=[],NativeInstance=WebAssembly.Instance;
WebAssembly.Instance=class extends NativeInstance{constructor(...args){super(...args);for(const value of Object.values(this.exports))if(value instanceof WebAssembly.Memory)memories.push(value);}};
(async()=>{
  const core=await import('./core.mjs');
  const config=core.PROFILES.find(c=>c.id===workerData.candidate);
  if(!config)throw Error('Unknown candidate');
  const started=performance.now();
  const libraries={};libraries[config.engine]=require(workerData.entries[config.engine]);
  const initMs=performance.now()-started;
  const image={width:workerData.width,height:workerData.height,data:new Uint8ClampedArray(workerData.pixels)};
  let firstHash,result;const times=[];
  for(let i=0;i<workerData.iterations;i++){
    const start=performance.now();result=await core.processCandidate(image,config.id,libraries);
    times.push(performance.now()-start);
    const hash=crypto.createHash('sha256').update(result.indices).digest('hex');
    if(firstHash&&hash!==firstHash)throw Error('Nondeterministic output');firstHash=hash;
  }
  const usage=process.memoryUsage();
  parentPort.postMessage({indices:result.indices,passthrough:result.passthrough,hash:firstHash,initMs,times,
    memory:{heapUsed:usage.heapUsed,external:usage.external,arrayBuffers:usage.arrayBuffers,wasmCommittedBytes:memories.reduce((sum,m)=>sum+m.buffer.byteLength,0)}},[result.indices.buffer]);
})().catch(e=>{parentPort.postMessage({error:e.message});});
