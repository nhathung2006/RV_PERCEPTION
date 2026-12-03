/** End-to-end check against a running sim/server.py on localhost:8000. */
import {chromium} from '../node_modules/playwright/index.mjs';
import assert from 'node:assert/strict';
import {mkdir,writeFile} from 'node:fs/promises';

const output=new URL('../test-output/',import.meta.url);
await mkdir(output,{recursive:true});
const browser=await chromium.launch({
  executablePath:process.env.SIM_BROWSER || (process.platform==='win32'
    ? 'C:/Program Files/Google/Chrome/Application/chrome.exe' : undefined),
  headless:true,
  args:['--use-angle=swiftshader','--enable-unsafe-swiftshader'],
});
try {
  const page=await browser.newPage({viewport:{width:1440,height:1100},acceptDownloads:true});
  const errors=[];
  page.on('pageerror',error=>errors.push(error.message));
  await page.goto('http://127.0.0.1:8000');
  await page.waitForFunction(()=>document.getElementById('connection').classList.contains('online'));
  await page.waitForFunction(()=>document.getElementById('rawState').textContent.startsWith('{'));
  await page.waitForFunction(()=>typeof JSON.parse(document.getElementById('rawState').textContent).estimated_lateral_m==='number');
  const dimensions=await page.locator('#camera').evaluate(c=>[c.width,c.height,c.getBoundingClientRect().width,c.getBoundingClientRect().height]);
  assert.deepEqual(dimensions,[640,480,640,480]);
  const waitState=async expression=>page.waitForFunction(expression);
  await page.locator('#target').selectOption('2');
  await waitState(()=>JSON.parse(document.getElementById('rawState').textContent).target_id===2);
  await page.locator('#clear').click();
  await waitState(()=>JSON.parse(document.getElementById('rawState').textContent).state.flags.target_lost);
  await page.locator('h1').click();
  await page.keyboard.press('3');
  await waitState(()=>JSON.parse(document.getElementById('rawState').textContent).target_id===3);

  await page.locator('#target').selectOption('1');
  await page.locator('#preset').selectOption('still');
  await waitState(()=>JSON.parse(document.getElementById('rawState').textContent).target_id===1);
  await page.locator('#clear').click();
  await page.locator('#overlay').click({position:{x:320,y:200}});
  assert.equal(await page.locator('#target').inputValue(),'1');
  await page.locator('#clear').click();
  await page.locator('#minimap').click({position:{x:140,y:147}});
  assert.equal(await page.locator('#target').inputValue(),'1');
  await waitState(()=>JSON.parse(document.getElementById('rawState').textContent).target_id===1);

  await page.locator('#latency').fill('500');
  await page.locator('#latency').dispatchEvent('input');
  await waitState(()=>JSON.parse(document.getElementById('rawState').textContent).state.flags.stale);
  await page.locator('#latency').fill('0');
  await page.locator('#latency').dispatchEvent('input');
  await waitState(()=>!JSON.parse(document.getElementById('rawState').textContent).state.flags.stale);
  await page.locator('#letterbox').check();
  await waitState(()=>JSON.parse(document.getElementById('rawState').textContent).state.p_raw!==null);
  const raw=await page.locator('#rawState').textContent();
  assert.equal(JSON.parse(raw).state.flags.target_lost,false);
  await page.locator('#worldPitch').fill('5');
  await page.locator('#worldPitch').dispatchEvent('change');
  await waitState(()=>JSON.parse(document.getElementById('rawState').textContent).state.box[1]>325);
  await page.locator('#sync').click();
  await waitState(()=>JSON.parse(document.getElementById('rawState').textContent).state.box[1]<300);
  await page.locator('#worldPitch').fill('0');
  await page.locator('#worldPitch').dispatchEvent('change');
  await page.locator('#sync').click();

  await page.locator('#record').click();
  await page.waitForFunction(()=>parseInt(document.getElementById('recordInfo').textContent)>=8);
  await page.locator('#record').click();
  const recording=await page.locator('#download').evaluate(async a=>fetch(a.href).then(r=>r.text()));
  const truth=await page.locator('#downloadTruth').evaluate(async a=>fetch(a.href).then(r=>r.text()));
  await writeFile(new URL('browser-session.jsonl',output),recording);
  await writeFile(new URL('browser-session.truth.jsonl',output),truth);
  const frames=recording.trim().split('\n').map(JSON.parse);
  assert.ok(frames.length>=8);
  assert.ok(frames.every(f=>f.image_width===640 && f.detections.length<=1));
  assert.ok(frames.some(f=>f.detections[0]?.track_id===1));
  await page.screenshot({path:new URL('simulator.png',output).pathname.replace(/^\/(?=[A-Z]:)/,'')});

  const before=JSON.parse(await page.locator('#rawState').textContent()).truth.root_forward;
  await page.locator('h1').click(); await page.keyboard.down('w');
  await page.waitForFunction(previous=>{
    const result=JSON.parse(document.getElementById('rawState').textContent);
    return result.truth.root_forward<previous-.1;
  },before);
  await page.keyboard.up('w');
  const offline=await browser.newPage({viewport:{width:1440,height:1100}});
  offline.on('pageerror',error=>errors.push(error.message));
  await offline.goto('http://127.0.0.1:8000/?ws=9999');
  await offline.waitForFunction(()=>parseFloat(document.getElementById('clock').textContent)>.2);
  assert.equal(await offline.locator('#connection').textContent(),'Estimator offline');
  assert.deepEqual(errors,[]);
  console.log('Browser checks passed: exact canvas, bridge, four selection paths, latency, config sync, letterbox, recording, driving and offline scene.');
} finally {
  await browser.close();
}
