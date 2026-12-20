// node tests/web.mjs path/to/gridfurl out/web
import {createHash} from 'node:crypto';
import {createServer} from 'node:http';
import {execFileSync} from 'node:child_process';
import {readFileSync as read, writeFileSync as write, mkdtempSync, rmSync, unlinkSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {resolve, join} from 'node:path';
import {pathToFileURL} from 'node:url';
import assert from 'node:assert/strict';

const cli=resolve(process.argv[2]), dir=resolve(process.argv[3]||'out/web');
const {open,openRemote,openBlob,compile}=await import(pathToFileURL(join(dir,'gridfurl.mjs')));
const wasm=read(join(dir,'gridfurl.wasm'));
const module=new WebAssembly.Module(wasm);
const raw=a=>Buffer.from(a.buffer,a.byteOffset,a.byteLength);
const tmp=mkdtempSync(join(tmpdir(),'gridfurl-test-'));
const path=basename=>join(tmp,basename);

function run(...args) {return execFileSync(cli,args,{encoding:'utf8'});}
function encode(name,input,shape,tile,error,level) {
  const f=path(name+'.f32'), b=path(name+'.gfz'), g=path(name+'-decoded.f32');
  write(f,raw(input));
  run('pack',f,b,'--shape',shape.join('x'),'--tile',tile.join('x'),'--error',String(error),
      '--level',level,'--threads','3');
  run('unpack',b,g,'--threads','2');
  const data=read(b), reference=read(g);
  assert(JSON.parse(run('verify',b,f)).verified);
  for(const p of [b,f,g])unlinkSync(p);
  return {data,reference};
}
function corrupt(data,at) {
  const copy=Buffer.from(data); copy[at]^=1; return copy;
}
async function checkRanges(data,reference,shape) {
  let calls=[],downloads=0;
  const server=createServer((req,res)=>{
    if(req.url==='/gridfurl.wasm') {
      downloads++;
      res.writeHead(200,{'Content-Type':'application/wasm'});
      res.end(wasm);
      return;
    }
    if(req.url==='/whole'){res.writeHead(200);res.end(data);return;}
    const [,a,b]=/^bytes=(\d+)-(\d+)$/.exec(req.headers.range);
    const start=Number(a),end=Math.min(Number(b)+1,data.length);
    const payload=data.subarray(start,end);
    const wrong=req.url==='/wrong';
    calls.push([start,end]);
    res.writeHead(206,{'Content-Range':'bytes '+(wrong?1:start)+'-'+(end-1)+'/'+data.length});
    res.end(payload);
  });
  await new Promise(r=>server.listen(0,'127.0.0.1',r));
  const base='http://127.0.0.1:'+server.address().port;
  try {
    const [a,b]=await Promise.all([compile(base+'/gridfurl.wasm'),compile(base+'/gridfurl.wasm')]);
    assert.equal(a,b);assert.equal(downloads,1);
    const seekable=await openBlob(a,new Blob([data]));
    assert(!seekable.local);
    assert(raw(await seekable.getSeries(0,0)).equals(reference.subarray(0,shape[2]*4)));
    const remote=await openRemote(a,base+'/range');
    assert(!remote.local);
    assert.throws(()=>remote.decode());
    const before=calls.length;
    await assert.rejects(remote.getSeries(0,0,1));
    const subsets=await Promise.all([remote.getSeries(35,55),remote.getSeries(0,0)]);
    assert(calls.length-before<=2, 'expected at most one payload request per cell');
    for(const [start] of calls.slice(before))assert(start>=16384);
    const start=(35*shape[1]+55)*shape[2]*4;
    assert(raw(subsets[0]).equals(reference.subarray(start,start+shape[2]*4)));
    assert(raw(subsets[1]).equals(reference.subarray(0,shape[2]*4)));
    assert(calls.reduce((n,[a,b])=>n+b-a,0)<data.length);
    const full=await openRemote(a,base+'/whole');
    assert(full.local && raw(full.decode()).equals(reference));
    await assert.rejects(openRemote(a,base+'/wrong'));
    console.log('Byte ranges, parallel cells, complete response, protocol checks, single module fetch passed.');
  } finally {server.closeAllConnections?.(); await new Promise(r=>server.close(r));}
}

try {
  const vectors=JSON.parse(read(new URL('./vectors.json', import.meta.url),'utf8'));
  for(const v of vectors) {
    const archive=open(module,Buffer.from(v.gfz_base64,'base64'));
    assert.equal(archive.maxError,v.max_error);
    assert.deepEqual(archive.shape.slice(3-archive.rank),v.shape);
    const decoded=raw(archive.decode());
    assert.equal(createHash('sha256').update(decoded).digest('hex'),v.decoded_sha256);
  }
  console.log('Eight fixed v1 vectors passed.');
  const shape=[91,115,43], tile=[7,11,13], n=shape.reduce((v,k)=>v*k,1);
  const src=Float32Array.from({length:n},(_,i)=>Math.sin(i*.011)+3*Math.cos(.023*(i%43))+i%13*.002);
  const u=new Uint32Array(src.buffer);
  u.set([0x80000000,0x7fc01234,0xff800000,0x7f800000,1,0xffa005a5],42);
  for(const [name,error] of [['fast',.02],['balanced',.01],['compact',.001],['exact',0]]) {
    const {data,reference}=encode(name,src,shape,tile,error,error?name:'fast');
    const r=open(module,data);
    assert.deepEqual(r.shape,shape);assert.deepEqual(r.tile,tile);
    assert.equal(r.fileBytes,data.length);assert.equal(r.rank,3);
    assert.throws(()=>r.decode(256));
    const full=r.decode();
    assert(raw(full).equals(reference),name+' differs from native');
    if(!error)assert(raw(full).equals(raw(src)));
    for(const i of [0,1,255,256,r.count-1]){
      const b=r.locate(i),values=await r.getTile(i);
      for(let y=0;y<b.rows;y++)for(let x=0;x<b.cols;x++) {
        const dst=((b.y+y)*shape[1]+b.x+x)*shape[2]+b.t;
        const from=(y*b.cols+x)*b.steps;
        assert(raw(values.subarray(from,from+b.steps)).equals(reference.subarray(dst*4,4*(dst+b.steps))));
      }
    }
    await assert.rejects(r.getTile(-1));
    await assert.rejects(r.getSeries(-1,0));
    assert.throws(()=>open(module,data.subarray(1)));
    assert.throws(()=>open(module,data.subarray(0,data.length-1)));
    assert.throws(()=>open(module,corrupt(data,64)));
    assert.throws(()=>open(module,corrupt(data,data.length-1)).decode());
    if(name==='balanced')await checkRanges(data,reference,shape);
    console.log(name,r.count,'tiles',r.fileBytes,'bytes, native and Wasm are bit-identical.');
  }
  for(const [name,value] of [['zero',0],['constant',1.25]]){
    const {data,reference}=encode(name,new Float32Array(997).fill(value),[997],[128],0,'fast');
    const r=open(module,data);
    assert(raw(r.decode()).equals(reference));
    assert.equal(r.rank,1);
  }
} finally {
  // Only the private directory created above is removed.
  rmSync(tmp,{force:true,recursive:true});
}
