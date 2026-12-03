/** Run with sim/server.py serving localhost:8000. */
import {chromium} from '../node_modules/playwright/index.mjs';
import {FOLLOW_DEFAULTS} from '../follow_stub.js';
import assert from 'node:assert/strict';
import {mkdir} from 'node:fs/promises';
import {fileURLToPath} from 'node:url';

await mkdir(new URL('../test-output/',import.meta.url),{recursive:true});
const browser=await chromium.launch({
  executablePath:process.env.SIM_BROWSER||(process.platform==='win32'?'C:/Program Files/Google/Chrome/Application/chrome.exe':undefined),
  headless:true,args:['--use-angle=swiftshader','--enable-unsafe-swiftshader'],
});
try {
  const page=await browser.newPage({viewport:{width:1440,height:1200}});
  const errors=[];page.on('pageerror',e=>{errors.push(e.message);console.error('Page error:',e.message);});
  await page.goto('http://127.0.0.1:8000');
  await page.waitForFunction(()=>document.getElementById('rawState').textContent.startsWith('{'));
  assert.equal(await page.locator('#follow').isChecked(),false);
  assert.equal(await page.locator('[data-follow-key]').count(),Object.keys(FOLLOW_DEFAULTS).length);
  await page.locator('#preset').selectOption('still');
  await page.locator('#distance').fill('3');
  await page.locator('#distance').dispatchEvent('change');
  await page.locator('#follow').check();
  await page.waitForFunction(()=>document.getElementById('controllerCommand').textContent.match(/v 0\.[1-9]/));
  await page.locator('#distance').fill('0.9');
  await page.locator('#distance').dispatchEvent('change');
  await page.waitForFunction(()=>document.getElementById('controllerState').textContent==='REVERSE');
  await page.waitForFunction(()=>document.getElementById('controllerCommand').textContent.includes('v -'));
  await page.locator('#latency').fill('500');
  await page.locator('#latency').dispatchEvent('input');
  await page.waitForFunction(()=>document.getElementById('controllerState').textContent==='SAFE_STOP');
  assert.ok((await page.locator('#controllerCommand').textContent()).includes('v 0.000'));
  await page.locator('#latency').fill('0');await page.locator('#latency').dispatchEvent('input');
  await page.locator('#clear').click();
  await page.waitForFunction(()=>document.getElementById('controllerState').textContent==='SAFE_STOP');
  await page.locator('#target').selectOption('1');
  await page.locator('#distance').fill('0.4');await page.locator('#distance').dispatchEvent('change');
  await page.waitForFunction(()=>document.getElementById('collisionRisk').textContent.includes('COLLISION RISK'));
  assert.equal(await page.locator('#controllerState').textContent(),'SAFE_STOP');
  await page.locator('#follow').uncheck();
  await page.locator('#distance').fill('1.5');await page.locator('#distance').dispatchEvent('change');
  await page.locator('#record').click();
  await page.waitForFunction(()=>parseInt(document.getElementById('recordInfo').textContent)>=5);
  await page.locator('#record').click();
  const sidecar=await page.locator('#downloadTruth').evaluate(a=>fetch(a.href).then(r=>r.text()));
  for (const row of sidecar.trim().split('\n').map(JSON.parse)) {
    assert.ok(Number.isFinite(row.v)&&Number.isFinite(row.w));
    assert.equal(typeof row.state,'string');assert.equal(typeof row.reason,'string');
    assert.equal(row.follow.config.cmd_timeout_s,FOLLOW_DEFAULTS.cmd_timeout_s);
  }
  await page.locator('#followConfig').click();
  await page.locator('#followProfile').selectOption('convergence');
  assert.equal(await page.locator('#follow-max_reverse_time_s').inputValue(),'6');
  assert.equal(await page.locator('#follow-far_stop_inset_px').inputValue(),'7');
  await page.locator('#resetFollowConfig').click();
  assert.equal(await page.locator('#follow-max_reverse_time_s').inputValue(),'4');
  await page.locator('#follow-a_rev').fill('0.3');
  await page.locator('#follow-a_rev').dispatchEvent('change');
  assert.equal(await page.locator('#followConfigError').textContent(),'');
  await page.screenshot({path:fileURLToPath(new URL('../test-output/follow-stub.png',import.meta.url)),fullPage:true});
  assert.deepEqual(errors,[]);
  console.log('Follow browser checks passed: default OFF, editable config, forward/reverse, safe stop, collision UI and sidecar commands.');
} finally { await browser.close(); }
