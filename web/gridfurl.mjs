// No dependencies. One compiled module can be shared across workers.
// Keep the .gfz representation unencoded at the HTTP layer for byte ranges.
const modules = new Map();
const check = (ok, reason) => { if (!ok) throw Error('GridFurl: ' + reason); };
const bytes = x => x instanceof Uint8Array ? x : new Uint8Array(x);

export function compile(url = new URL('./gridfurl.wasm', import.meta.url)) {
  const key = String(url);
  if (!modules.has(key)) {
    const pending = fetch(url).then(async response => {
      check(response.ok, 'decoder unavailable');
      return WebAssembly.compile(await response.arrayBuffer());
    }).catch(err => { modules.delete(key); throw err; });
    modules.set(key, pending);
  }
  return modules.get(key);
}

function instance(module, header) {
  const w = new WebAssembly.Instance(module).exports;
  const ptr = w.input();
  const put = (at, data) => {
    const missing = at + data.length - w.memory.buffer.byteLength;
    if (missing > 0) w.memory.grow(Math.ceil(missing / 65536));
    new Uint8Array(w.memory.buffer, at, data.length).set(data);
  };
  check(header.length >= 64, 'short header');
  put(ptr, header.subarray(0,64));
  const size = w.header();
  check(size > 0 && size <= 60 * 1024 * 1024, 'unsupported header or index size');
  const dv = new DataView(header.buffer, header.byteOffset, 64);
  const u32 = i => dv.getUint32(i, true);
  const shape = [u32(12), u32(16), u32(20)];
  const tile = [header[24]+1, header[25]+1, header[26]+1];
  const fileBytes = u32(40) + u32(44) * 4294967296;
  return { w, ptr, size, put, shape, tile, fileBytes,
           rank:header[9], maxError:dv.getFloat32(28,true) };
}

function reader(engine, prefix, local, read) {
  const {w, ptr, size, put, shape, tile, rank, fileBytes, maxError} = engine;
  check(prefix.length >= size && (!local || local.length === fileBytes), 'file size mismatch');
  put(ptr, prefix.subarray(0,size));
  const count = w.open(size);
  check(count > 0, 'invalid index');
  const [ny,nx,nt] = shape, [sy,sx,st] = tile;
  const bx = Math.ceil(nx/sx), bt = Math.ceil(nt/st);
  function locate(id) {
    check(Number.isInteger(id) && id>=0 && id<count, 'invalid tile number');
    const y = Math.floor(id/(bx*bt))*sy, x = Math.floor(id/bt)%bx*sx, t = id%bt*st;
    return { id, y, x, t, rows:Math.min(sy,ny-y), cols:Math.min(sx,nx-x), steps:Math.min(st,nt-t),
             start:w.offset(id), end:w.offset(id+1) };
  }
  function unpack(block, payload) {
    check(payload.length === block.end-block.start, 'tile length mismatch');
    put(ptr+size,payload);
    const result = w.tile(block.id, payload.length);
    check(result, 'bad tile ' + block.id);
    return new Float32Array(w.memory.buffer,result,block.rows*block.cols*block.steps);
  }
  async function span(a,b) {
    if (local || b<=prefix.length) return prefix.subarray(a,b);
    if (a===b) return new Uint8Array(0);
    if (a>=prefix.length) return read(a,b);
    const data=new Uint8Array(b-a);
    data.set(prefix.subarray(a));
    data.set(await read(prefix.length,b),prefix.length-a);
    return data;
  }
  async function getTile(id) {
    const b = locate(id);
    return unpack(b,await span(b.start,b.end)).slice();
  }
  async function getSeries(y,x,maxBytes=512*1024*1024) {
    check(Number.isInteger(y) && Number.isInteger(x) && y>=0 && y<ny && x>=0 && x<nx,'invalid cell');
    check(nt*4<=maxBytes,'series exceeds output limit');
    const id = (Math.floor(y/sy)*bx+Math.floor(x/sx))*bt;
    const out = new Float32Array(nt);
    // Blocks along the last dimension are adjacent on disk. Fetch them
    // together, bounded even for archives with very long time series.
    for (let j=id;j<id+bt;) {
      const start=w.offset(j);
      let end=j+1;
      while(end<id+bt && w.offset(end+1)-start<=4194304) end++;
      const data=await span(start,w.offset(end));
      for(;j<end;j++) {
        const b=locate(j);
        const values=unpack(b,data.subarray(b.start-start,b.end-start));
        const k=((y-b.y)*b.cols+x-b.x)*b.steps;
        out.set(values.subarray(k,k+b.steps),b.t);
      }
    }
    return out;
  }
  function decode(maxBytes=512*1024*1024) {
    check(local, 'whole-grid decode requires a local archive');
    check(ny*nx*nt*4 <= maxBytes,'grid exceeds output limit');
    const dst = new Float32Array(ny*nx*nt);
    for(let id=0;id<count;id++) {
      const b=locate(id);
      const a=unpack(b,local.subarray(b.start,b.end));
      let k=0;
      for(let y=0;y<b.rows;y++) {
        if(nt===b.steps) {
          const n=b.cols*nt;
          dst.set(a.subarray(k,k+n),((b.y+y)*nx+b.x)*nt);
          k+=n;
        } else for(let x=0;x<b.cols;x++) {
          dst.set(a.subarray(k,k+b.steps),((b.y+y)*nx+b.x+x)*nt+b.t);
          k+=b.steps;
        }
      }
    }
    return dst;
  }
  return Object.freeze({ rank, shape:Object.freeze(shape), tile:Object.freeze(tile),
    fileBytes, indexBytes:size, maxError, count, local:!!local, locate, getTile, getSeries, decode });
}

// Accepts a compiled module and a Uint8Array or ArrayBuffer.
export function open(module, data) {
  const b=bytes(data);
  return reader(instance(module,b), b, b);
}

export async function openRemote(module,url,{signal}={}) {
  let total;
  async function range(start,end) {
    const response=await fetch(url,{signal,headers:{Range:'bytes='+start+'-'+(end-1)}});
    if(response.status===200 && !start && !total) {
      const body=new Uint8Array(await response.arrayBuffer());
      return body;
    }
    const match=/^bytes (\d+)-(\d+)\/(\d+)$/.exec(response.headers.get('Content-Range') || '');
    check(response.status===206 && match,'missing byte range');
    const length=Number(match[3]);
    check(Number.isSafeInteger(length) && length>=64 && (!total || length===total) &&
          Number(match[1])===start && Number(match[2])===Math.min(end,length)-1,
          'incorrect byte range');
    total=length;
    const data=new Uint8Array(await response.arrayBuffer());
    check(data.length===Math.min(end,length)-start,'short byte range');
    return data;
  }
  const prefix=await range(0,16384);
  return openRanges(module,prefix,total,range);
}

// Binary local files are seekable. Never read the entire File to open it.
export function openBlob(module,blob) {
  const read=async (a,b)=>new Uint8Array(await blob.slice(a,b).arrayBuffer());
  return read(0,16384).then(b=>openRanges(module,b,blob.size,read));
}

async function openRanges(module,prefix,total,range) {
  if(!total || prefix.length===total) return open(module,prefix);
  const engine=instance(module,prefix);
  check(engine.fileBytes===total,'wrong representation length');
  if(prefix.length<engine.size) {
    const all=new Uint8Array(engine.size);
    all.set(prefix);
    all.set(await range(prefix.length,all.length),prefix.length);
    prefix=all;
  }
  return reader(engine,prefix,null,range);
}
