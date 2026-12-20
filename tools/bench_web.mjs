// Measure random last-axis reads with the actual JavaScript and Wasm build.
// The in-memory range adapter copies the requested bytes like Blob.slice.
// No disk access or network round trip is included in the query timing.
import {readFileSync, openSync, closeSync, readSync, fstatSync} from 'node:fs';
import {resolve, join} from 'node:path';
import {pathToFileURL} from 'node:url';
import {performance} from 'node:perf_hooks';
import {createHash} from 'node:crypto';

const [, , name, directory = 'out/web', rawInput] = process.argv;
if (!name) throw Error('node tools/bench_web.mjs file.gfz [out/web] [original.f32]');
const dir = resolve(directory);
const {openBlob} = await import(pathToFileURL(join(dir, 'gridfurl.mjs')));
const wasm = readFileSync(join(dir, 'gridfurl.wasm'));
const data = readFileSync(name);
let requests = 0, fetched = 0;
const source = {
  size:data.length,
  slice(start, end) {
    const b = data.subarray(start, end);
    requests++;
    fetched += b.length;
    return {async arrayBuffer() { return b.buffer.slice(b.byteOffset, b.byteOffset + b.length); }};
  }
};
const module = new WebAssembly.Module(wasm);
const field = await openBlob(module, source);
const initial = {requests, bytes:fetched};
const [ny, nx, nt] = field.shape;
const input = rawInput ? openSync(rawInput, 'r') : null;
const rows = [];
const digest = createHash('sha256');
let state = 7921453;
function random(length) {
  state = (Math.imul(state, 1664525) + 1013904223) >>> 0;
  return Math.floor(state * length / 4294967296);
}
let peak = 0, checked = 0;
try {
  if (input !== null && fstatSync(input).size !== ny*nx*nt*4) throw Error('wrong reference length');
  for (let i = -16; i < 512; i++) {
    const y = random(ny), x = random(nx);
    requests = fetched = 0;
    const before = performance.now();
    const series = await field.getSeries(y, x);
    const ms = performance.now()-before;
    if (series.length !== nt) throw Error('short series');
    if (i < 0) continue;
    rows.push({requests, bytes:fetched, ms});
    const bytes = Buffer.from(series.buffer,series.byteOffset,series.byteLength);
    digest.update(bytes);
    if (input !== null) {
      const ref = Buffer.allocUnsafe(nt*4);
      if (readSync(input,ref,0,ref.length,(y*nx+x)*nt*4) !== ref.length) throw Error('short input');
      for (let j = 0; j < nt; j++) {
        const a = ref.readFloatLE(j*4);
        if (!Number.isFinite(a) || field.maxError === 0) {
          if (ref.readUInt32LE(j*4) !== bytes.readUInt32LE(j*4)) throw Error('literal mismatch');
        } else {
          const delta = Math.abs(series[j] - a);
          if (!(delta <= field.maxError)) throw Error('error bound exceeded');
          peak = Math.max(peak, delta);
        }
        checked++;
      }
    }
  }
} finally {
  if (input !== null) closeSync(input);
}
function stats(key) {
  const v = rows.map(r=>r[key]).sort((a,b)=>a-b);
  return {median:(v[255]+v[256])/2, p95:v[Math.ceil(.95*v.length)-1],
          max:v[v.length-1], mean:v.reduce((a,b)=>a+b,0)/v.length};
}
console.log(JSON.stringify({
  runtime:process.version, shape:field.shape, tile:field.tile,
  wasmBytes:wasm.length, archiveBytes:data.length, indexBytes:field.indexBytes, initial,
  queries:rows.length, requests:stats('requests'), bytes:stats('bytes'), ms:stats('ms'),
  checked, maxAbs:checked ? peak : null, digest:digest.digest('hex')
},null,2));
