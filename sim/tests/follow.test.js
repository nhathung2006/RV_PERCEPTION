import test from 'node:test';
import assert from 'node:assert/strict';
import {FollowController, FOLLOW_DEFAULTS, ActuatorModel, rearClearance} from '../follow_stub.js';

const DT=1/30;
function state(zone='FAR', values={}) {
  return {zone,distance_m:3,heading_error_deg:0,range_error_px:-30,
    p_smoothed:[320,270],box:[160,300,480,400],flags:{},...values};
}
function controller(config={}) {
  const c=new FollowController(config);
  c.setRearClearance({ok:true,reason:'clear'});
  return c;
}
function near(values={}) {
  return state('TOO_NEAR',{distance_m:.7,range_error_px:30,p_smoothed:[320,430],...values});
}
function run(c,s,seconds=1) {
  let out;
  for (let i=0;i<Math.round(seconds/DT);i++) out=c.update({...s},DT);
  return out;
}

test('angular sign, clamps, smooth deadband and all-zone tracking',()=>{
  for (const zone of ['FAR','IN_BOX','OFF_CENTER','TOO_NEAR']) {
    assert.ok(controller().update(state(zone,{heading_error_deg:10}),1).w<0);
    assert.ok(controller().update(state(zone,{heading_error_deg:-10}),1).w>0);
  }
  assert.equal(controller().update(state('IN_BOX',{heading_error_deg:1.99}),1).w,0);
  const tiny=controller().update(state('IN_BOX',{heading_error_deg:2.00001}),1).w;
  assert.ok(tiny<0 && Math.abs(tiny)<1e-6);
  assert.equal(controller().update(state('FAR',{heading_error_deg:100}),1).w,-1);
});
test('FAR distance gain, heading/edge/clip factors, turn in place and zero linear zones',()=>{
  assert.ok(run(controller(),state()).v>run(controller(),state('FAR',{distance_m:2.2})).v);
  const straight=run(controller(),state()).v;
  assert.ok(run(controller(),state('FAR',{heading_error_deg:15})).v<straight);
  assert.equal(run(controller(),state('FAR',{heading_error_deg:26})).v,0);
  assert.equal(run(controller(),state('IN_BOX')).v,0);
  assert.equal(run(controller(),state('OFF_CENTER')).v,0);
  assert.ok(run(controller(),state('FAR',{distance_m:null})).v>0);
  const edge=run(controller(),state('FAR',{range_error_px:-.01,p_smoothed:[320,299.99]}));
  assert.ok(edge.v<.001);
  const clipped=run(controller(),state('FAR',{flags:{left_clipped:true}})).v;
  assert.ok(Math.abs(clipped/straight-.5)<1e-8);
});
test('reverse requires sustained entry, rejects spikes and ignores lateral zone once reversing',()=>{
  const c=controller();
  assert.equal(run(c,near(),.1).v,0);
  run(c,state('IN_BOX'),.1);
  assert.equal(run(c,near(),.1).v,0);
  let out=run(c,near(),.2);
  assert.equal(out.debug.state,'REVERSE');
  assert.ok(out.v<0);
  out=run(c,near({zone:'OFF_CENTER',heading_error_deg:10}),.2);
  assert.equal(out.debug.state,'REVERSE');
  assert.ok(out.v<0 && out.w<0);
});
test('reverse hysteresis holds through jitter between exit and entry thresholds',()=>{
  const c=controller();run(c,near(),.3);
  for (const offset of [3,-4,4,-9,2,-5]) {
    const out=c.update(near({range_error_px:Math.max(0,offset),
      p_smoothed:[320,400+offset]}),DT);
    assert.equal(out.debug.state,'REVERSE');
  }
  assert.equal(c.update(near({range_error_px:0,p_smoothed:[320,389]}),DT).debug.state,'HOLD');
});
test('bottom clipped reverse fallback, disabled reverse and rear wall/person blocking',()=>{
  const out=run(controller(),near({distance_m:null,flags:{bottom_clipped:true}}),1);
  assert.equal(out.v,-FOLLOW_DEFAULTS.v_rev_clipped);
  assert.equal(run(controller({reverse_enabled:false}),near(),1).v,0);
  const c=controller();c.setRearClearance({ok:false,reason:'person 4 behind'});
  const blocked=run(c,near(),1);
  assert.equal(blocked.v,0);assert.equal(blocked.debug.state,'HOLD');
  assert.match(blocked.debug.reason,/person 4/);
  assert.equal(rearClearance({x:0,z:0,yaw:0},[{id:4,x:0,z:.3}],[],FOLLOW_DEFAULTS).ok,false);
  assert.equal(rearClearance({x:0,z:0,yaw:0},[],[{x1:-1,x2:1,z1:.2,z2:.3}],FOLLOW_DEFAULTS).ok,false);
  assert.equal(rearClearance({x:0,z:0,yaw:Math.PI},[{id:4,x:0,z:.3}],[],FOLLOW_DEFAULTS).ok,true);
  assert.equal(rearClearance({x:0,z:0,yaw:Math.PI/4},[],
    [{x1:-.3,x2:-.2,z1:-1,z2:1}],FOLLOW_DEFAULTS).ok,false);
});
test('distance/time budgets latch until a valid non-near interval',()=>{
  for (const config of [{max_reverse_dist_m:.03,max_reverse_time_s:20},
                        {max_reverse_time_s:.3,max_reverse_dist_m:10}]) {
    const c=controller(config);
    let out=run(c,near(),2);
    assert.equal(out.debug.state,'HOLD');
    assert.equal(out.debug.budget_exhausted,true);
    assert.equal(out.v,0);
    assert.match(out.debug.reason,/budget exhausted/);
    assert.equal(run(c,near(),1).v,0);
    run(c,state('IN_BOX'),.5);
    assert.equal(run(c,near(),.3).v,0);
    run(c,state('IN_BOX'),1.1);
    out=run(c,near(),.3);
    assert.equal(out.debug.state,'REVERSE');
  }
});
test('reverse to HOLD dwell to forward has no direct sign flip',()=>{
  const c=controller();run(c,near(),.6);
  let output=c.update(state(),DT);
  assert.equal(output.debug.state,'HOLD');
  let stopped=0,forward=false;
  for (let i=0;i<60;i++) {
    const previous=output;
    output=c.update(state(),DT);
    assert.ok(!(previous.v<0 && output.v>0));
    if (previous.v===0) stopped+=DT;
    if (output.v>0) { assert.ok(stopped>=FOLLOW_DEFAULTS.direction_change_dwell_s-DT);forward=true;break; }
  }
  assert.equal(forward,true);
});
test('stale/lost/timeout stop both outputs immediately, bypassing slew',()=>{
  for (const flag of ['stale','target_lost']) {
    const c=controller();run(c,state('FAR',{heading_error_deg:12}),1);
    const out=c.update(state('FAR',{flags:{[flag]:true}}),DT);
    assert.equal(out.v,0);assert.equal(out.w,0);assert.equal(out.debug.state,'SAFE_STOP');
  }
  const c=controller();run(c,state(),1);
  const sample=state();
  c.update(sample,DT);
  let out;
  for (let i=0;i<12;i++) out=c.update(sample,DT);
  assert.equal(out.v,0);assert.equal(out.w,0);
  assert.match(out.debug.reason,/timeout/);
});
test('slew limits, braking and reverse turn scaling',()=>{
  const c=controller();
  let out=c.update(state('FAR',{heading_error_deg:20}),DT);
  assert.ok(out.v<=FOLLOW_DEFAULTS.a_fwd*DT);
  assert.ok(Math.abs(out.w)<=FOLLOW_DEFAULTS.alpha_max*DT);
  out=run(c,state(),1);
  const brake=c.update(state('IN_BOX'),DT);
  assert.ok(out.v-brake.v<=FOLLOW_DEFAULTS.a_brake*DT+1e-10);
  assert.ok(out.v-brake.v>FOLLOW_DEFAULTS.a_fwd*DT);
  const r=run(controller(),near({heading_error_deg:10}),1);
  const f=run(controller(),state('IN_BOX',{heading_error_deg:10}),1);
  assert.ok(Math.abs(r.w/f.w-FOLLOW_DEFAULTS.reverse_turn_scale)<1e-8);
});
test('actuator delay/lag are optional and safe stop flushes stored motion',()=>{
  const actuator=new ActuatorModel({...FOLLOW_DEFAULTS,command_delay_s:.1,actuator_lag_s:.2});
  assert.equal(actuator.update({v:1,w:.3},DT).v,0);
  let out;
  for (let i=0;i<10;i++) out=actuator.update({v:1,w:.3},DT);
  assert.ok(out.v>0 && out.v<1);
  out=actuator.update({v:0,w:0},DT,true);
  assert.deepEqual(out,{v:0,w:0});
  assert.equal(actuator.update({v:0,w:0},DT).v,0);
});
test('budget reset requires a continuous fresh interval',()=>{
  const c=controller({max_reverse_time_s:.3});
  run(c,near(),1);
  run(c,state('IN_BOX'),.6);
  run(c,state('IN_BOX',{flags:{stale:true}}),.2);
  run(c,state('IN_BOX'),.5);
  assert.equal(run(c,near(),.2).debug.budget_exhausted,true);
});
test('rear blocking during reverse exits to HOLD and stale reverse stops instantly',()=>{
  const c=controller();
  run(c,near(),.5);
  c.setRearClearance({ok:false,reason:'rear wall blocked'});
  const stop=c.update(near(),DT);
  assert.equal(stop.debug.state,'HOLD');
  assert.ok(stop.v>=-.25 && stop.debug.desired_v===0);
  assert.match(stop.debug.reason,/rear wall/);
  const safe=c.update(near({flags:{stale:true}}),DT);
  assert.equal(safe.v,0);assert.equal(safe.w,0);
});
test('optional lag reaches dwell and permits forward after reverse',()=>{
  const c=controller({actuator_lag_s:.15});
  const actuator=new ActuatorModel(c.config);
  for (let i=0;i<30;i++) {
    const command=c.update(near(),DT);
    c.observeAppliedVelocity(actuator.update(command,DT).v);
  }
  let forward=false;
  for (let i=0;i<150;i++) {
    const command=c.update(state(),DT);
    const actual=actuator.update(command,DT);
    c.observeAppliedVelocity(actual.v);
    if (command.v>0) { forward=true;break; }
  }
  assert.equal(forward,true);
});
test('one retained near sample cannot confirm reverse without new observations',()=>{
  const c=controller();
  const sample=near();
  for (let i=0;i<8;i++) {
    const out=c.update(sample,DT);
    assert.equal(out.v,0);
    assert.notEqual(out.debug.state,'REVERSE');
  }
  assert.equal(run(c,near(),.2).debug.state,'REVERSE');
});
test('HOLD cancels pending delayed reverse and accounts only its braking tail',()=>{
  const c=controller({command_delay_s:1,max_reverse_dist_m:.1,max_reverse_time_s:20});
  const actuator=new ActuatorModel(c.config);
  let traveled=0;
  for (let i=0;i<150;i++) {
    const command=c.update(near(),DT);
    const actual=actuator.update(command,DT,command.debug.safe_stop);
    c.observeAppliedVelocity(actual.v);
    traveled+=Math.max(0,-actual.v)*DT;
  }
  assert.ok(traveled<.14,'delayed reverse continued beyond braking allowance: '+traveled);
  assert.equal(actuator.actual.v,0);
  assert.equal(c.mode,'HOLD');
});
test('rear blocked before delayed reverse starts cannot initiate motion',()=>{
  const c=controller({command_delay_s:1});
  const actuator=new ActuatorModel(c.config);
  for (let i=0;i<15;i++) {
    const command=c.update(near(),DT);
    const actual=actuator.update(command,DT,command.debug.safe_stop);
    c.observeAppliedVelocity(actual.v);
    assert.equal(actual.v,0);
  }
  c.setRearClearance({ok:false,reason:'rear wall blocked'});
  const command=c.update(near(),DT);
  const actual=actuator.update(command,DT,command.debug.safe_stop);
  assert.equal(command.debug.state,'HOLD');
  assert.equal(actual.v,0);
});
test('submillimeter actuator lag tails do not prevent budget reset',()=>{
  const c=controller({actuator_lag_s:.15});
  const actuator=new ActuatorModel(c.config);
  function tick(s) {
    const command=c.update(s,DT);
    c.observeAppliedVelocity(actuator.update(command,DT,command.debug.safe_stop).v);
    return command;
  }
  for (let i=0;i<30;i++) tick(near());
  for (let i=0;i<180;i++) tick(state('IN_BOX'));
  assert.equal(c.budgetExhausted,false);
  assert.equal(c.reverseTime,0);
  let command;
  for (let i=0;i<10;i++) command=tick(near());
  assert.equal(command.debug.state,'REVERSE');
});
