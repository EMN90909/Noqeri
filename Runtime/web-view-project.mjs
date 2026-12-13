// First-generation Noqeri-only web app builder. Does not silently treat
// the bounded view DSL as Stage-2 typed NIR or auto-install npm packages.
import {lstat, mkdir, readFile, readdir, realpath, copyFile, writeFile, rm} from 'node:fs/promises'
import {createHash} from 'node:crypto'
import {execFile} from 'node:child_process'
import {promisify} from 'node:util'
import {brotliCompressSync,gzipSync,constants as zlibConstants} from 'node:zlib'
import {resolve,relative,join,dirname,extname,sep} from 'node:path'
import {fileURLToPath,pathToFileURL} from 'node:url'
import {renderToHtml} from './noqeri-web-runtime.mjs'
import {compileView,isViewSource,parseView} from './web-view-compiler.mjs'
import {compileWeb} from './web-compiler.mjs'
import {compileTheme,criticalTheme} from './noqeri-web-theme.mjs'
const ASSETS=new Set('.css .html .htm .js .mjs .json .svg .png .jpg .jpeg .gif .webp .ico .woff .woff2 .txt .webmanifest .wasm'.split(' '))
const under=(root,path)=>{const rel=relative(root,path);return rel===''||(rel!=='..'&&!rel.startsWith('..'+sep)&&!rel.startsWith(sep))}
export async function buildViewProject({source,out,checkSource=null}={}) {
 if(checkSource!==null && typeof checkSource!=='function')throw TypeError('checkSource must be a function')
 const input=await realpath(resolve(source)),output=resolve(out)
 if(under(input,output)||under(output,input))throw Error('source and output directories must not contain one another')
 const all=[];
 async function walk(dir){
  for(const entry of await readdir(dir,{withFileTypes:true})){
   if(entry.name==='node_modules'||entry.name==='.git')continue
   const path=join(dir,entry.name),st=await lstat(path)
   if(st.isSymbolicLink())throw Error('Noqeri web: symlinks forbidden: '+path)
   if(st.isDirectory()){await walk(path);continue}
   if(!st.isFile()||(!ASSETS.has(extname(path).toLowerCase())&&extname(path).toLowerCase()!=='.noqeri'))throw Error('unsupported web asset: '+path)
   all.push(path)
  }
 }
 await walk(input)
 all.sort((a, b) => a.localeCompare(b)); // Deterministic output order across filesystems.
 const entries=new Map(),viewAst=new Map(),modules=new Set();
 for(const file of all.filter(x=>x.endsWith('.noqeri'))){
  const code=await readFile(file,'utf8');entries.set(file,code)
  if(isViewSource(code))viewAst.set(file,parseView(code))
 }
 const main=join(input,'main.noqeri'),mainAst=viewAst.get(main);
 if(!mainAst||(mainAst.view===null&&!mainAst.routes.length))throw Error('Noqeri view project requires main.noqeri containing a view or route')
 const htmlFiles=all.filter(p=>/\.(?:html|htm)$/.test(p))
 const outputPaths=new Set();
 for(const file of all){
  const rel=relative(input,file),target=rel.endsWith('.noqeri')?rel.replace(/\.noqeri$/,'.mjs'):rel;
  if(target.replaceAll('\\','/').startsWith('__noqeri/immutable/'))throw Error('reserved immutable asset namespace');
  if(outputPaths.has(target))throw Error('duplicate output asset: '+target)
  outputPaths.add(target)
 }
 if(outputPaths.has('__noqeri/runtime.mjs')||outputPaths.has('__noqeri/theme.css')||outputPaths.has('__noqeri/manifest.json')||outputPaths.has('__noqeri/assets.json'))throw Error('reserved Noqeri framework output path')
 const mapFile=join(input,'web.importmap.json')
 let importmap=null
 if(all.includes(mapFile)){
  const raw=await readFile(mapFile,'utf8')
  if(raw.length>64*1024)throw Error('importmap exceeds 64KiB')
  importmap=JSON.parse(raw)
  if(!importmap||typeof importmap!=='object'||Array.isArray(importmap)||!importmap.imports||typeof importmap.imports!=='object'||Array.isArray(importmap.imports))throw Error('web.importmap.json requires imports object')
  for(const [name,url] of Object.entries(importmap.imports)){
   if(!/^[a-zA-Z0-9@][a-zA-Z0-9@._/-]*$/.test(name)||name.includes('..')||typeof url!=='string'||!(/^(?:https:\/\/|\/(?!\/)|\.\/)/.test(url)))throw Error('unsafe web import map: '+name)
   if(url.startsWith('./')||url.startsWith('/')){
    const p=resolve(input,url.replace(/^\.?\//,''))
    if(!under(input,p)||!all.includes(p))throw Error('missing import map target: '+url)
   }
  }
 }
 let usesNativeUI=false;
 for(const [file,ast] of viewAst){
  for(const wasm of ast.wasmImports){
   const path=resolve(dirname(file),wasm.specifier)
   if(!under(input,path)||!all.includes(path))throw Error('missing or unsafe WASM module: '+wasm.specifier)
   const bytes=await readFile(path)
   if(bytes.byteLength<8||bytes.byteLength>16*1024*1024||bytes[0]!==0||bytes[1]!==97||bytes[2]!==115||bytes[3]!==109)
    throw Error('invalid WASM module: '+wasm.specifier)
  }
  for(const i of ast.imports){
   if(i.kind==='js'){
    if(i.specifier.startsWith('.')){
     const path=resolve(dirname(file),i.specifier)
     if(!under(input,path)||!all.includes(path))throw Error('missing or unsafe JavaScript module: '+i.specifier)
    } else if(!Object.hasOwn(importmap?.imports||{},i.specifier))
     throw Error('import js "'+i.specifier+'" needs explicit web.importmap.json mapping')
   }else{
    if(i.specifier==='noqeri/ui'){
     usesNativeUI=true;
     if(file!==main)throw Error('bundled noqeri/ui must be imported by the root main.noqeri');
     if(outputPaths.has('noqeri/ui.mjs'))throw Error('reserved Noqeri UI output path');
     continue;
    }
    const path=resolve(dirname(file),i.specifier+'.noqeri')
    if(!under(input,path)||!viewAst.has(path))throw Error('Noqeri UI package missing local component source: '+i.specifier)
    modules.add(path)
   }
  }
 }
 const importScript=prefix=>{
  if(!importmap)return '';
  const adjusted={...importmap,imports:Object.fromEntries(Object.entries(importmap.imports).map(([name,url])=>[name,url.startsWith('./')?prefix+url.slice(2):url]))};
  return '<script type="importmap">'+JSON.stringify(adjusted).replace(/</g,'\\u003c')+'</script>';
 };
 const mapScript=importScript('./');
 const batchSetting=process.env.NOQERI_WEB_BUILD_CONCURRENCY??'8';
 if(!/^(?:[1-9]|1[0-6])$/.test(batchSetting))
  throw Error('NOQERI_WEB_BUILD_CONCURRENCY must be an integer from 1 to 16');
 const batchSize=Number(batchSetting);
 await mkdir(output,{recursive:true})
 const fingerprints=new Map(),immutable=new Set();
 const storeImmutable=async(bytes,extension)=>{
  const digest=createHash('sha256').update(bytes).digest('hex');
  const name='__noqeri/immutable/'+digest+extension;
  const path=join(output,name);
  await mkdir(dirname(path),{recursive:true});
  try{await writeFile(path,bytes,{flag:'wx'})}catch(error){
   if(error.code!=='EEXIST')throw error;
   const stat=await lstat(path);
   if(!stat.isFile()||stat.isSymbolicLink()||!(await readFile(path)).equals(bytes))throw Error('immutable asset collision: '+name);
  }
  immutable.add(name);return name;
 };
 const runtimeName=await storeImmutable(await readFile(fileURLToPath(new URL('./noqeri-web-runtime.mjs',import.meta.url))),'.mjs');
 async function emitAsset(file){
  const rel=relative(input,file),destination=join(output,rel)
  await mkdir(dirname(destination),{recursive:true})
  if(file.endsWith('.noqeri')){
   const sourceText=entries.get(file)
   if(checkSource&&!viewAst.has(file))await checkSource(file,new TextEncoder().encode(sourceText))
   const result=relative(dirname(rel.replace(/\.noqeri$/,'.mjs')),runtimeName).replaceAll('\\','/')
   const runtimeImport=result.startsWith('.')?result:'./'+result
   const compiled=viewAst.has(file)?compileView(sourceText,{runtimeImport}):compileWeb(sourceText)
   await writeFile(destination.replace(/\.noqeri$/,'.mjs'),compiled)
  }else if(file.endsWith('.html')||file.endsWith('.htm')){
   let html=await readFile(file,'utf8')
   html=html.replace(/\b(src|href)(\s*=\s*["'])([^"']+)(["'])/gi,(all,attr,eq,ref,q)=>{
    if(/^[a-z][a-z0-9+.-]*:|^\/\//i.test(ref)||ref.startsWith('#'))return all
    const [path,suffix='']=ref.split(/([?#].*)/,2)
    const resolved=resolve(dirname(file),path)
    if(!under(input,resolved))throw Error('HTML reference escapes project: '+ref)
    return attr+eq+path.replace(/\.noqeri$/i,'.mjs')+suffix+q
   })
   if(mapScript&&/<script\s+type=["']importmap["']/i.test(html))throw Error('duplicate browser importmap');
   const prefix=relative(dirname(relative(input,file)),'__noqeri/theme.css').replaceAll('\\','/');
   const href=prefix.startsWith('.')?prefix:'./'+prefix;
   const additions='<link rel="stylesheet" href="'+href+'">'+mapScript;
   const head=/<head[^>]*>/i;
   html=head.test(html)?html.replace(head,text=>text+additions):additions+html;
   await writeFile(destination,html)
  } else await copyFile(file,destination)
 }
 // Bounded parallel I/O avoids one read/write round trip per asset while
 // limiting open file descriptors on lightweight development machines.
 for(let offset=0;offset<all.length;offset+=batchSize)
  await Promise.all(all.slice(offset,offset+batchSize).map(emitAsset));
 await mkdir(join(output,'__noqeri'),{recursive:true})
 await copyFile(fileURLToPath(new URL('./noqeri-web-runtime.mjs',import.meta.url)),join(output,'__noqeri/runtime.mjs'));
 const themeCSS=compileTheme(mainAst.theme);
 await writeFile(join(output,'__noqeri/theme.css'),themeCSS);
 const wasmIslands=mainAst.islands.map(island=>{
  const wasm=mainAst.wasmImports.find(item=>item.alias===island.module);
  return {module:island.module,src:wasm.specifier,selector:island.selector,when:island.when};
 });
 await writeFile(join(output,'__noqeri/manifest.json'),JSON.stringify({
  schema:1,framework:'noqeri-web',rendering:'ssr-hydrate',server:'native-noqeri',
  javascript:'explicit-interop',wasm_islands:wasmIslands,routes:mainAst.routes.map(route=>route.path)
 },null,2)+'\n');
 if(usesNativeUI){
  const ui=await readFile(fileURLToPath(new URL('../Lib/web/ui.noqeri',import.meta.url)),'utf8');
  await mkdir(join(output,'noqeri'),{recursive:true});
  await writeFile(join(output,'noqeri/ui.mjs'),compileView(ui,{runtimeImport:'../'+runtimeName}));
 }
 // Fingerprint leaf assets; CSS with relative dependencies keeps its original
 // location until a dependency-aware bundler can rewrite those references.
 for(const name of [...outputPaths,'__noqeri/theme.css']){
  const extension=extname(name).toLowerCase();
  if(!/^(?:\.css|\.png|\.jpe?g|\.gif|\.webp|\.ico|\.woff2?|\.svg|\.wasm)$/.test(extension))continue;
  const path=join(output,name),stat=await lstat(path);
  if(!stat.isFile()||stat.isSymbolicLink()||stat.size>16*1024*1024)continue;
  const bytes=await readFile(path);
  if(extension==='.css'&&/url\s*\(|@import/i.test(bytes.toString('utf8')))continue;
  fingerprints.set(name.replaceAll('\\','/'),await storeImmutable(bytes,extension));
 }
 const assetManifest=Object.fromEntries([...fingerprints,['__noqeri/runtime.mjs',runtimeName]]);
 await writeFile(join(output,'__noqeri/assets.json'),JSON.stringify(assetManifest,null,2)+'\n');
 const browserEntries=[],routePreloads=new Map();
 let browserEntry='main.mjs';
 // Route modules share live ESM state from the entry. They are imported only
 // when visited, and the previous route stays rendered until the new chunk loads.
 if(!htmlFiles.length&&mainAst.routes.length>1&&!mainAst.islands.length){
  const chunks=new Map();
  const compiled=compileView(entries.get(main),{runtimeImport:'./'+runtimeName,routeChunks:chunks});
  const modules=new Map([['main.browser.mjs',compiled],...chunks]);
  for(const [name,code] of modules){
   if(outputPaths.has(name))throw Error('reserved browser route output: '+name);
   await writeFile(join(output,name),code);browserEntries.push(name);
  }
  browserEntry='main.browser.mjs';
  mainAst.routes.forEach((route,index)=>routePreloads.set(route.path,'__noqeri_route_'+index+'.mjs'));
 }
 // Explicit build-time optimizer; native static/SSR builds remain Node-free.
 const optimizer=process.env.NOQERI_WEB_ESBUILD;
 if(optimizer&&!htmlFiles.length&&!mainAst.islands.length&&!importmap&&[...viewAst.values()].every(ast=>ast.imports.every(i=>i.kind!=='js'))){
  if(!/^(?:\/|[A-Za-z]:[\\/])/.test(optimizer))throw Error('NOQERI_WEB_ESBUILD must be an absolute executable path');
  const bundleDir='__noqeri/bundle',meta='__noqeri/bundle-meta.json';
  if([...outputPaths].some(name=>name.replaceAll('\\','/').startsWith(bundleDir+'/')||name===meta))throw Error('reserved bundle output');
  await mkdir(join(output,bundleDir),{recursive:true});
  await promisify(execFile)(optimizer,[browserEntry,'--bundle','--splitting','--format=esm','--platform=browser','--minify','--tree-shaking=true','--outdir='+bundleDir,'--out-extension:.js=.mjs','--entry-names=entry-[hash]','--chunk-names=chunk-[hash]','--metafile='+meta],{cwd:output,timeout:60000,maxBuffer:1024*1024});
  const info=JSON.parse(await readFile(join(output,meta),'utf8'));
  const entry=Object.entries(info.outputs).find(([,item])=>item.entryPoint===browserEntry);
  if(!entry)throw Error('optimizer did not produce browser entry');
  for(const [route,name] of routePreloads){const chunk=Object.entries(info.outputs).find(([,item])=>item.entryPoint===name);if(chunk)routePreloads.set(route,chunk[0]);else routePreloads.delete(route);}
  browserEntry=entry[0];browserEntries.push(...Object.keys(info.outputs),meta);
 }
 let routePages=0;
 const generatedPages=[];
 // Only prerender the restricted Noqeri view subset. External JS, async data,
 // subscriptions, persistence and on.mount are browser-only: never execute
 // third-party packages or browser-dependent behavior during a build.
 const safePrerender=!htmlFiles.length &&
   !mainAst.loads.length && !mainAst.subscriptions.length && !mainAst.mounts.length &&
   !mainAst.states.some(s=>s.persistent) &&
   [...viewAst.values()].every(ast=>ast.imports.every(i=>i.kind!=='js') &&
      !ast.mounts.length && !ast.loads.length && !ast.subscriptions.length &&
      !ast.states.some(s=>s.persistent));
 const containsEvents=node=>Array.isArray(node)?node.some(containsEvents):Boolean(node&&typeof node==='object'&&(Object.keys(node.events||{}).length||(node.children||[]).some(containsEvents)));
 const staticOnly=safePrerender&&!mainAst.routes.length&&[...viewAst.values()].every(ast=>!ast.states.some(s=>s.mutable)&&!ast.motions.length&&!ast.islands.length&&!ast.mounts.length&&!ast.loads.length&&!ast.subscriptions.length);
 let prerender=null,staticMarkup=null;
 if(safePrerender){
   const entry=await import(pathToFileURL(join(output,'main.mjs')).href);
   if(typeof entry.render!=='function')throw Error('Noqeri prerender entry has no render function');
   prerender=route=>renderToHtml(entry.render(route),{markers:true});
   if(staticOnly){const tree=entry.render('/');if(!containsEvents(tree))staticMarkup=renderToHtml(tree);}
 }
 if(!htmlFiles.length){
  // Critical extraction is always safe for a proven static page. Interactive
  // pages opt in so applications can first qualify their first-paint styling.
  const critical=Boolean(prerender&&(staticMarkup!==null||process.env.NOQERI_WEB_CRITICAL_CSS==='1'));
  const loader=critical&&staticMarkup===null?await storeImmutable(Buffer.from("for(const link of document.querySelectorAll('[data-noqeri-deferred-style]')){if(link.sheet)link.media='all';else link.addEventListener('load',()=>{link.media='all'},{once:true});}\n"),'.mjs'):null;
  const htmlFor=async(prefix,route='/')=>{
   const css=all.includes(join(input,'styles.css'))?'<link rel="stylesheet" href="'+prefix+(fingerprints.get('styles.css')||'styles.css')+'">':'';
   const markup=staticMarkup??(prerender?prerender(route):'');
   const full=prefix+(fingerprints.get('__noqeri/theme.css')||'__noqeri/theme.css');
   let styles='<link rel="stylesheet" href="'+full+'">';
   if(critical){
    const extracted=criticalTheme(themeCSS,markup);
    const criticalName=await storeImmutable(Buffer.from(extracted),'.css');
    styles='<link rel="stylesheet" href="'+prefix+criticalName+'">';
    if(loader)styles+='<link rel="stylesheet" href="'+full+'" media="print" data-noqeri-deferred-style><noscript><link rel="stylesheet" href="'+full+'"></noscript>';
   }
   const preload=routePreloads.has(route)?'<link rel="modulepreload" href="'+prefix+routePreloads.get(route)+'">':'';
   return '<!doctype html>\n<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Noqeri web</title>'+styles+css+preload+importScript(prefix)+'</head><body><main id="app">'+markup+'</main>'+(loader?'<script type="module" src="'+prefix+loader+'"></script>':'')+(staticMarkup===null?'<script type="module" src="'+prefix+browserEntry+'"></script>':'')+'</body></html>\n';
  };
  await writeFile(join(output,'index.html'),await htmlFor('./'));
  generatedPages.push('index.html');
  for(const route of mainAst.routes){
   if(route.path==='/')continue;
   const segments=route.path.slice(1).split('/');
   const location=join(output,...segments,'index.html');
   if(outputPaths.has(join(...segments,'index.html')))throw Error('route output collides with source asset: '+route.path);
   await mkdir(dirname(location),{recursive:true});
   await writeFile(location,await htmlFor('../'.repeat(segments.length),route.path));
   generatedPages.push(relative(output,location));
   routePages++;
  }
 }
 // Rewrite only known leaf references in generated HTML; keep authored
 // HTML's semantics (including base URLs, import maps and inline scripts).
 for(const name of generatedPages){
  const file=join(output,name),html=await readFile(file,'utf8');
  const rewritten=html.replace(/\b(src|href)(\s*=\s*["'])([^"']+)(["'])/gi,(whole,attr,eq,value,quote)=>{
   if(!value.startsWith('/')||value.startsWith('//')||/[?#]/.test(value))return whole;
   const mapped=fingerprints.get(value.slice(1));
   return mapped?attr+eq+'/'+mapped+quote:whole;
  });
  if(rewritten!==html)await writeFile(file,rewritten);
 }
 const compressible=/\.(?:html?|css|m?js|json|svg|wasm|txt|webmanifest)$/i;
 const emitted=new Set([...outputPaths,'__noqeri/runtime.mjs','__noqeri/theme.css','__noqeri/manifest.json',...generatedPages,...browserEntries,...immutable,'__noqeri/assets.json',...(usesNativeUI?['noqeri/ui.mjs']:[])]);
 for(const name of emitted){
  if(!compressible.test(name))continue;
  const path=join(output,name),stat=await lstat(path);
  if(stat.isSymbolicLink()||!stat.isFile())throw Error('unsafe compression input: '+name);
  const bytes=stat.size>=1024&&stat.size<=16*1024*1024?await readFile(path):null;
  for(const [suffix,compress] of [['.br',b=>brotliCompressSync(b,{params:{[zlibConstants.BROTLI_PARAM_QUALITY]:5}})],['.gz',b=>gzipSync(b,{level:6})]]){
   const sidecar=path+suffix;await rm(sidecar,{force:true});
   if(bytes){const encoded=compress(bytes);if(encoded.length<bytes.length)await writeFile(sidecar,encoded,{flag:'wx'});}
  }
 }
 return {files:all.length+(htmlFiles.length?0:1)+3+(usesNativeUI?1:0)+routePages,html:Math.max(1,htmlFiles.length)+routePages,compiled:entries.size,views:viewAst.size,wasmIslands:wasmIslands.length,source:input,output}
}
