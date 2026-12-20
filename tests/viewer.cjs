// Optional UI smoke test after building out/GridFurl.html.
// Use a development installation of playwright-core and its two browsers.
const {chromium,webkit}=require('playwright-core');
const {resolve}=require('node:path');
const {pathToFileURL}=require("node:url");
const assert=require("node:assert/strict");
async function test(browser,kind,w) {
  const mobile=w<=768, h=mobile?844:949;
  const page=await browser.newPage({locale:"zh-CN",viewport:{width:w,height:h},acceptDownloads:true,hasTouch:mobile,deviceScaleFactor:1,offline:kind==='chrome'});
  let errors=[],remote=[];
  page.on('pageerror',e=>errors.push(e.message));
  page.on('request',req=>{if(/^https?:/.test(req.url()))remote.push(req.url());});
  if(kind==='webkit') await page.route(/^https?:/,route=>route.abort());
  await page.goto(pathToFileURL(resolve('out/GridFurl.html')).href);
  if(errors.length || await page.isVisible('#alert'))throw Error(errors+' '+await page.innerText('#alert'));
  await page.waitForSelector('body[data-ready="1"]',{timeout:4000});
  assert.equal(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth),true);
  assert.equal(await page.innerText('#title'),'山地气温场');
  await page.click('#language');
  assert.equal(await page.innerText('#title'),'Mountain air temperature');
  assert.equal(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth),true);
  assert.match(await page.textContent('.credits pre'),/Apache License/);
  assert.match(await page.innerText('#detail'),/Full decode/);
  const before=await page.innerText('#cell');
  await page[mobile?'tap':'click']('#map',{position:{x:72,y:130}});
  const selected=await page.innerText('#cell');
  assert.notEqual(before,selected);
  await page.click('#language');
  assert.equal(await page.innerText('#cell'),selected);
  await page.click('#levels [data-id=compact]');
  const size=await page.innerText('#ratio');
  await page.click('#levels [data-id=fast]');
  assert.notEqual(size,await page.innerText('#ratio'));
  await page.click('#modes [data-id=error]');
  await page.click('#play');await page.waitForFunction(()=>document.querySelector('#time').textContent!=='14:00');await page.click('#play');
  assert.match(await page.innerText('#mapTag'),/绝对误差/);
  await page.click('#modes [data-id=source]');
  const dl=page.waitForEvent('download',{timeout:5000});
  await page.click('#export');
  const f=await dl;
  assert.equal(f.suggestedFilename(),'GridFurl-fast.gfz');
  const path=await f.path();
  await page.setInputFiles('#file',path);
  await page.waitForFunction(()=>document.querySelector('#mapTag').textContent==='切片 1 / 24',null,{timeout:5000});
  await page.click('#language');
  assert.equal(await page.innerText('#mapTag'),'Slice 1 / 24');
  assert.equal(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth),true);
  await page.click('#back');
  await page.waitForSelector('#levels');
  await page.setInputFiles('#file',{name:'bad.gfz',mimeType:'application/octet-stream',buffer:Buffer.alloc(87)});
  await page.waitForSelector('#alert',{timeout:3000});
  assert.deepEqual(errors,[]);assert.deepEqual(remote,[]);
  await page.close();
  console.log(kind,w,'OK');
}
(async()=>{
for(const [kind,b] of [['chrome',chromium],['webkit',webkit]]){
  if(process.argv[2] && process.argv[2]!==kind) continue;
  const exe=kind==='chrome'?process.env.GRIDFURL_CHROMIUM:undefined;
  const browser=await b.launch({headless:true,executablePath:exe});
  try{for(const width of [320,390,768,1410])await test(browser,kind,width)}finally{await browser.close()}
}})().catch(e=>{console.error(e.message,e.stack?.slice(0,300));process.exitCode=1;});
