// node examples/build_demo.mjs PATH_TO_CLI [WEB_DIR] [OUTPUT.html]
import {readFileSync as read,writeFileSync as write,mkdtempSync,rmSync,mkdirSync} from 'node:fs';
import {resolve,dirname,join} from 'node:path';
import {fileURLToPath} from 'node:url';
import {execFileSync} from 'node:child_process';
import {dimensions,makeField} from './field.mjs';
if(!process.argv[2]) throw Error('Supply the path to the GridFurl CLI');
const cli=resolve(process.argv[2]);
const here=dirname(fileURLToPath(import.meta.url));
const web=resolve(process.argv[3]||'out/web');
const output=resolve(process.argv[4]||'out/GridFurl.html');
const asset=name=>read(join(web,name)).toString('base64');
const data={wasm:asset('gridfurl.wasm'),js:asset('gridfurl.mjs'),levels:{}};
mkdirSync(dirname(output),{recursive:true});
const tmp=mkdtempSync(join(dirname(output),'demo-'));
function cliJson(...args){return JSON.parse(execFileSync(cli,args,{encoding:'utf-8'}));}
try {
  const raw=join(tmp,'field.f32');
  write(raw,Buffer.from(makeField().buffer));
  for (const level of ['fast','balanced','compact']) {
    const path=join(tmp,level+'.gfz');
    const meta=cliJson('pack',raw,path,'--shape',dimensions.join('x'),'--level',level,
                       '--error','0.25','--threads','4');
    const check=cliJson('verify',path,raw);
    if(!check.verified || check.max_abs>0.25) throw Error('validation failed');
    data.levels[level]=read(path).toString('base64');
    console.log(level,meta.file_bytes,'bytes, max error',check.max_abs);
  }
  const notices=['NOTICE','LICENSE'].map(f=>read(join(here,'..',f),'utf8').trim()).join('\n\n');
  const page=read(join(here,'viewer.html'),'utf8')
    .replace('/*NOTICES*/',()=>notices.replaceAll('&','&amp;').replaceAll('<','&lt;').replaceAll('>','&gt;'))
    .replace('/*FIELD_MODULE*/',()=>read(join(here,'field.mjs'),'utf8'))
    .replace('/*DEMO_PAYLOAD*/',()=>JSON.stringify(data));
  write(output,page);
  console.log(output,Buffer.byteLength(page),'bytes');
} finally {
  rmSync(tmp,{recursive:true,force:true});
}
