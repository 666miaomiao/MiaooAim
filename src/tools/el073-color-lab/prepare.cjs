const fs=require('node:fs'),path=require('node:path'),crypto=require('node:crypto');
const {spawnSync}=require('node:child_process');
const root=path.resolve(__dirname,'../..');
const cache=path.join(root,'output/el073-color-lab');
const specs=require('./dependencies.json');
const hash=(bytes,algorithm='sha256',encoding='hex')=>crypto.createHash(algorithm).update(bytes).digest(encoding);
function inside(parent,child){const relative=path.relative(parent,child);return relative!==''&&!relative.startsWith('..')&&!path.isAbsolute(relative);}
async function cachedDownload(url,file,verify){
  if(fs.existsSync(file)){const bytes=fs.readFileSync(file);if(!verify(bytes))throw Error('Cached integrity mismatch: '+path.basename(file));return bytes;}
  const response=await fetch(url,{redirect:'error',signal:AbortSignal.timeout(30000)});
  if(!response.ok)throw Error('Download failed: HTTP '+response.status);
  const chunks=[];let size=0;
  for await(const chunk of response.body){size+=chunk.length;if(size>16*1024*1024)throw Error('Download exceeds limit');chunks.push(chunk);}
  const bytes=Buffer.concat(chunks);
  if(!verify(bytes))throw Error('Downloaded artifact failed integrity check');
  fs.writeFileSync(file,bytes,{flag:'wx'});return bytes;
}
function tar(args){
  const r=spawnSync(process.platform==='win32'?'tar.exe':'tar',args,{encoding:'utf8',windowsHide:true,maxBuffer:8*1024*1024});
  if(r.status!==0)throw Error('Archive inspection failed: '+(r.error?.message||r.stderr));
  return r.stdout;
}
async function prepare(){
  fs.mkdirSync(path.join(cache,'packages'),{recursive:true});
  fs.mkdirSync(path.join(cache,'vendor'),{recursive:true});
  const result={createdAt:new Date().toISOString(),packages:{},installScriptsExecuted:false};
  for(const [key,s]of Object.entries(specs)){
    const archive=path.join(cache,'packages',s.archive);
    await cachedDownload(s.url,archive,b=>'sha512-'+hash(b,'sha512','base64')===s.integrity);
    const names=tar(['-tzf',archive]).trim().split(/\r?\n/);
    for(const name of names)if(!/^package\//.test(name)||name.includes('\\')||name.split('/').includes('..')||name.includes(':'))throw Error('Unsafe archive entry');
    const verbose=tar(['-tvzf',archive]).trim().split(/\r?\n/);
    if(verbose.some(line=>!/^[-d]/.test(line)))throw Error('Only regular files/directories are allowed');
    const stage=path.join(cache,'vendor',s.directory+'-verified');
    if(!inside(path.join(cache,'vendor'),stage))throw Error('Invalid extraction destination');
    if(!fs.existsSync(stage)){
      fs.mkdirSync(stage);tar(['-xzf',archive,'-C',stage]);
    }
    if(!inside(fs.realpathSync(path.join(cache,'vendor')),fs.realpathSync(stage)))throw Error('Extraction directory escapes cache');
    const packageRoot=path.join(stage,'package');
    const packageJson=JSON.parse(fs.readFileSync(path.join(packageRoot,'package.json'),'utf8'));
    if(packageJson.name!==s.name||packageJson.version!==s.version||packageJson.license!==s.license)throw Error('Package identity mismatch');
    // Compare every extracted file to the verified archive before importing code.
    const files={};
    for(const name of names.filter(n=>!n.endsWith('/'))){
      const file=path.join(stage,...name.split('/'));
      if(!inside(stage,file)||!inside(fs.realpathSync(stage),fs.realpathSync(file))||!fs.lstatSync(file).isFile())throw Error('Unexpected extracted file');
      const bytes=fs.readFileSync(file);
      const original=spawnSync(process.platform==='win32'?'tar.exe':'tar',['-xOf',archive,name],{windowsHide:true,maxBuffer:16*1024*1024});
      if(original.status!==0||!bytes.equals(original.stdout))throw Error('Extracted bytes differ: '+name);
      files[name.slice(8)]={bytes:bytes.length,sha256:hash(bytes)};
    }
    const supplements={};
    for(const extra of s.supplements){
      const file=path.join(cache,'packages',extra.file);
      const bytes=await cachedDownload(extra.url,file,b=>hash(b)===extra.sha256);
      supplements[extra.file]={bytes:bytes.length,sha256:hash(bytes),url:extra.url};
    }
    result.packages[key]={...s,packageRoot,files,supplements,declaredDependencies:packageJson.dependencies||{}};
  }
  fs.writeFileSync(path.join(cache,'dependency-report.json'),JSON.stringify(result,null,2)+'\n');
  return result;
}
module.exports={prepare,root,cache,hash};
if(require.main===module)prepare().then(r=>console.log(JSON.stringify({packages:Object.keys(r.packages),report:path.join(cache,'dependency-report.json'),installScriptsExecuted:false}))).catch(e=>{console.error(e.message);process.exitCode=1;});
