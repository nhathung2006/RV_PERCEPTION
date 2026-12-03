import * as THREE from './node_modules/three/build/three.module.js';
import {World,Random} from './world.js';
import {makeCamera,projectBody,projectPoint,relativeGround,toLetterbox} from './projection.js';
import {FollowController,FOLLOW_DEFAULTS,CONVERGENCE_PRESET,ActuatorModel,rearClearance} from './follow_stub.js';
import {detectionRecord,downloadJsonl} from './recording.js';

const $ = id => document.getElementById(id);
const configResponse = await fetch('/api/config').catch(()=>null);
const defaults = await (configResponse?.ok ? configResponse.json() : fetch('defaults.json').then(r=>r.json()));
const [width,height] = defaults.fallback_size;
const cameraFields = {Pitch:'pitch_deg',Fov:'horizontal_fov_deg',Height:'camera_height_m'};
let truthConfig = {...defaults,width,height};
let assumedConfig = {...defaults};
let world = new World(42);
let frame=0, paused=false, epoch=0;
let latest=null, socket=null, pending=[];
let boxes=new Map(), projections=new Map();
let recording=false, records=[], truthRecords=[];
let noise=new Random(43);
let stats={n:0,sum:0,absolute:0,squared:0};
const keys=new Set();
let followController=new FollowController({d_near:defaults.d_near,d_far:defaults.d_far});
let actuator=new ActuatorModel(followController.config);
let control=followController.stop('follow test stub disabled');
let appliedDrive={v:0,w:0};
let plotSamples=[];

function resetFollow() {
  followController.reset();
  actuator.reset();
  control=followController.stop('waiting for fresh TargetState');
  appliedDrive={v:0,w:0};
  plotSamples=[];
}
$('follow').onchange=resetFollow;

const parameterUnits={
  k_w:'1/s',w_max:'rad/s',heading_deadband_deg:'deg',k_v:'1/s',v_fwd_max:'m/s',
  v_min_move:'m/s',v_far_fallback:'m/s',heading_slow_deg:'deg',turn_in_place_deg:'deg',
  far_ramp_px:'px',far_stop_inset_px:'px',d_near:'m',d_far:'m',reverse_enter_px:'px',reverse_exit_px:'px',
  reverse_confirm_s:'s',k_r:'1/s',v_rev_min:'m/s',v_rev_max:'m/s',v_rev_clipped:'m/s',
  max_reverse_dist_m:'m',max_reverse_time_s:'s',budget_reset_s:'s',direction_change_dwell_s:'s',
  rear_clearance_m:'m',rear_person_radius_m:'m',collision_risk_m:'m',cmd_timeout_s:'s',
  a_fwd:'m/s²',a_rev:'m/s²',alpha_max:'rad/s²',a_brake:'m/s²',
  actuator_lag_s:'s',command_delay_s:'s',stopped_speed_mps:'m/s',
};
for (const [key,value] of Object.entries(followController.config)) {
  const label=document.createElement('label');
  const input=document.createElement('input');
  input.dataset.followKey=key;
  input.id='follow-'+key;
  if (typeof value==='boolean') {
    input.type='checkbox';input.checked=value;label.className='check';
    label.append(input,document.createTextNode(key));
  } else {
    input.type='number';input.step='any';input.value=value;
    label.append(document.createTextNode(key+(parameterUnits[key]?' · '+parameterUnits[key]:'')),input);
  }
  input.onchange=()=>{
    const next={};
    for (const field of document.querySelectorAll('[data-follow-key]')) {
      next[field.dataset.followKey]=field.type==='checkbox'?field.checked:Number(field.value);
    }
    try {
      const updated=new FollowController(next);
      followController=updated;actuator=new ActuatorModel(updated.config);
      control=updated.stop('follow parameters changed');
      plotSamples=[];$('followConfigError').textContent='';$('followProfile').value='custom';
    } catch (error) { $('followConfigError').textContent=error.message; }
  };
  $('followParameters').append(label);
}
function applyFollowProfile(config) {
  followController=new FollowController({...config,d_near:defaults.d_near,d_far:defaults.d_far});
  actuator=new ActuatorModel(followController.config);
  for (const field of document.querySelectorAll('[data-follow-key]')) {
    const value=followController.config[field.dataset.followKey];
    if (field.type==='checkbox') field.checked=value; else field.value=value;
  }
  resetFollow();$('followConfigError').textContent='';
}
$('resetFollowConfig').onclick=()=>{applyFollowProfile(FOLLOW_DEFAULTS);$('followProfile').value='default';};
$('followProfile').onchange=()=>{
  if ($('followProfile').value!=='custom') {
    applyFollowProfile($('followProfile').value==='convergence'?CONVERGENCE_PRESET:FOLLOW_DEFAULTS);
  }
};

const renderer = new THREE.WebGLRenderer({canvas:$('camera'),antialias:true});
renderer.setPixelRatio(1);
renderer.setSize(width,height,false);
renderer.outputColorSpace=THREE.SRGBColorSpace;
const scene=new THREE.Scene();
scene.background=new THREE.Color(0xd9e5e6);
scene.fog=new THREE.Fog(0xd9e5e6,13,36);
scene.add(new THREE.HemisphereLight(0xe9f5ff,0x667e62,2.3));
const light=new THREE.DirectionalLight(0xfff0cf,2.5);
light.position.set(4,9,3); scene.add(light);
const floor=new THREE.Mesh(new THREE.PlaneGeometry(150,150),
  new THREE.MeshStandardMaterial({color:0x899c90,roughness:1}));
floor.rotation.x=-Math.PI/2; floor.position.y=-.004; scene.add(floor);
const grid=new THREE.GridHelper(60,120,0x496e68,0x72897e);
grid.position.y=.001; scene.add(grid);
for (const person of world.people) scene.add(person.mesh);
for (const canvas of [$('overlay')]) { canvas.width=width; canvas.height=height; }
$('resolution').textContent=width+' × '+height+' · pinhole';
const ctx=$('overlay').getContext('2d');
const map=$('minimap').getContext('2d');
let camera=makeCamera(truthConfig,world.robot);

for (const person of world.people) {
  const option=document.createElement('option');
  option.value=person.id;
  option.textContent='Person '+person.id+' · '+person.height.toFixed(2)+' m';
  $('target').append(option);
}
$('target').value='1';

function setParameterFields(prefix, values) {
  for (const [suffix,key] of Object.entries(cameraFields)) $(prefix+suffix).value=values[key];
}
setParameterFields('world',truthConfig);
setParameterFields('assumed',assumedConfig);

function send(message) {
  if (socket?.readyState===WebSocket.OPEN) socket.send(JSON.stringify(message));
}
function resetStats() { stats={n:0,sum:0,absolute:0,squared:0}; }
function invalidate() {
  epoch++; pending=[]; latest=null; resetStats();
  resetFollow();
  send({type:'reset'});
}
function selectTarget(id) {
  world.target=id; $('target').value=id ?? '';
  invalidate(); refresh();
}
$('target').onchange=()=>selectTarget($('target').value ? Number($('target').value) : null);
$('clear').onclick=()=>selectTarget(null);
$('clearStats').onclick=resetStats;

function connect() {
  const wsPort=new URLSearchParams(location.search).get('ws')||8765;
  socket=new WebSocket('ws://127.0.0.1:'+wsPort);
  socket.onopen=()=>{
    $('connection').textContent='Python estimator online';
    $('connection').classList.add('online');
    pending=[]; latest=null;
    send({type:'configure',values:Object.fromEntries(Object.values(cameraFields).map(k=>[k,assumedConfig[k]]))});
  };
  socket.onclose=()=>{
    latest=null; pending=[];
    $('connection').textContent='Estimator offline';
    $('connection').classList.remove('online');
    setTimeout(connect,1500);
  };
  socket.onerror=()=>{};
  socket.onmessage=event=>{
    const response=JSON.parse(event.data);
    if (response.type==='error') { $('error').textContent=response.message; return; }
    if (response.type!=='state' || response.epoch!==epoch || response.target_id!==world.target) return;
    latest=response;
    $('rawState').textContent=JSON.stringify(response,null,2);
    const state=response.state;
    if (Number.isFinite(state.distance_m) && response.truth?.forward>0 &&
        !Object.values(state.flags).some(Boolean)) {
      const error=state.distance_m-response.truth.forward;
      stats.n++; stats.sum+=error; stats.absolute+=Math.abs(error); stats.squared+=error*error;
    }
    drawOverlay(); drawTelemetry();
  };
}
connect();

function configureAssumed() {
  const values={};
  for (const [suffix,key] of Object.entries(cameraFields)) values[key]=Number($('assumed'+suffix).value);
  assumedConfig={...assumedConfig,...values};
  invalidate(); send({type:'configure',values});
}
for (const [suffix,key] of Object.entries(cameraFields)) {
  $('world'+suffix).onchange=event=>{
    if (!event.target.checkValidity()) return;
    truthConfig[key]=Number(event.target.value);
    invalidate(); refresh();
  };
  $('assumed'+suffix).onchange=event=>{
    if (event.target.checkValidity()) configureAssumed();
  };
}
$('sync').onclick=()=>{
  setParameterFields('assumed',truthConfig); configureAssumed();
};
$('latency').oninput=()=>{
  $('latencyValue').textContent=$('latency').value+' ms';
};
for (const id of ['jitter','dropout','switch','letterbox']) $(id).onchange=invalidate;

function applyPreset() {
  world.setPreset($('preset').value,Number($('distance').value));
  world.step(0); invalidate(); refresh();
}
$('preset').onchange=applyPreset;
$('distance').onchange=()=>{ if ($('distance').checkValidity()) applyPreset(); };
$('reset').onclick=()=>{
  for (const person of world.people) {
    scene.remove(person.mesh);
    person.mesh.traverse(mesh=>{
      if (mesh.isMesh) { mesh.geometry.dispose(); mesh.material.dispose(); }
    });
  }
  const target=world.target;
  world=new World(Number($('seed').value));
  world.target=target; frame=0; noise=new Random(Number($('seed').value)+1);
  for (const person of world.people) {
    scene.add(person.mesh);
    $('target').options[person.id].textContent='Person '+person.id+' · '+person.height.toFixed(2)+' m';
  }
  if (recording) stopRecording();
  applyPreset();
};
function setPaused(value) {
  paused=value; $('pause').textContent=paused?'Resume':'Pause';
  $('step').disabled=!paused;
}
$('pause').onclick=()=>setPaused(!paused);
$('step').onclick=()=>{ if (paused) advance(); };
setPaused(false);

window.addEventListener('keydown',event=>{
  if (['INPUT','SELECT','TEXTAREA'].includes(event.target.tagName)) return;
  const key=event.key.toLowerCase();
  if (/^[1-6]$/.test(key)) selectTarget(Number(key));
  if (key==='0') selectTarget(null);
  if (['w','s','a','d','arrowup','arrowdown','arrowleft','arrowright'].includes(key)) {
    event.preventDefault(); keys.add(key);
  }
});
window.addEventListener('keyup',event=>keys.delete(event.key.toLowerCase()));
window.addEventListener('blur',()=>keys.clear());
function driveCommand() {
  const forward=(keys.has('w')||keys.has('arrowup')?1:0)-(keys.has('s')||keys.has('arrowdown')?1:0);
  const turn=(keys.has('a')||keys.has('arrowleft')?1:0)-(keys.has('d')||keys.has('arrowright')?1:0);
  followController.setRearClearance(rearClearance(world.robot,world.people,[],followController.config));
  control=followController.update(latest?.state,1/30);
  if (forward || turn) {
    followController.stop('manual override');
    actuator.reset();
    followController.observeAppliedVelocity(0);
    control={v:forward*.7,w:turn*.9,debug:{...control.debug,state:'MANUAL',reason:'manual driving override',safe_stop:false}};
    return {v:control.v,w:control.w};
  }
  if (!$('follow').checked) control=followController.stop('follow test stub disabled');
  const drive=actuator.update(control,1/30,control.debug.safe_stop);
  followController.observeAppliedVelocity(drive.v);
  return drive;
}

function targetTruth(person, projection) {
  if (!person) return null;
  const root=relativeGround(new THREE.Vector3(person.x,0,person.z),world.robot);
  const foot=projection?.foot ? relativeGround(projection.foot,world.robot) : root;
  return {...foot,root_forward:root.forward,root_lateral:root.lateral,
    foot_height:projection?.foot?.y ?? 0,body_height:person.height,
    visible_fraction:projection ? Math.max(0,Math.min(height,projection.raw[3])-Math.max(0,projection.raw[1]))/
      (projection.raw[3]-projection.raw[1]) : 0};
}

function refresh() {
  camera=makeCamera(truthConfig,world.robot);
  boxes=new Map(); projections=new Map();
  for (const person of world.people) {
    const projection=projectBody(person.mesh,camera,width,height);
    projections.set(person.id,projection);
    if (projection?.detection) boxes.set(person.id,projection.detection.bbox);
  }
  renderer.render(scene,camera); drawOverlay(); drawMap(); drawTelemetry();
}

function advance() {
  const drive=driveCommand();
  appliedDrive=drive;
  world.step(1/30,drive); frame++;
  $('drive').textContent='v '+drive.v.toFixed(2)+' m/s · ω '+drive.w.toFixed(2)+' rad/s';
  refresh();
  let bbox=boxes.get(world.target) ?? null;
  if (bbox && $('jitter').checked) {
    bbox=bbox.map((n,i)=>Math.max(0,Math.min(i%2?height:width,n+noise.between(-3,3))));
    if (bbox[2]<=bbox[0] || bbox[3]<=bbox[1]) bbox=null;
  }
  if ($('dropout').checked && noise.next()<.15) bbox=null;
  let trackId=world.target;
  if (trackId && $('switch').checked) trackId+=1000*Math.floor(frame/90);
  const person=world.people.find(p=>p.id===world.target);
  const truth=targetTruth(person,projections.get(world.target));
  const timestamp=frame*1000/30;
  const measurement={type:'frame',frame_id:frame,epoch,
    capture_monotonic_ms:timestamp,image_width:width,image_height:height,
    bbox:bbox && $('letterbox').checked ? toLetterbox(bbox,width,height).bbox : bbox,
    coordinate_space:$('letterbox').checked?'letterbox_320':'original',
    target_id:world.target,track_id:bbox?trackId:null,truth};
  if (socket?.readyState===WebSocket.OPEN) {
    pending.push({due:timestamp+Number($('latency').value),measurement});
    while (pending.length && pending[0].due<=timestamp+.0001) {
      const item=pending.shift();
      send({...item.measurement,now_ms:timestamp});
    }
  }
  if (recording) {
    records.push(detectionRecord(frame,bbox,trackId,world.target,width,height));
    truthRecords.push({frame_id:frame,capture_monotonic_ms:timestamp,seed:world.seed,
      world_camera:{...truthConfig},estimator_assumed:{...assumedConfig},robot:{...world.robot},
      preset:world.preset,epoch,latency_ms:Number($('latency').value),target_id:world.target,track_id:trackId,
      coordinate_space:measurement.coordinate_space,
      faults:{jitter:$('jitter').checked,dropout:$('dropout').checked,id_switch:$('switch').checked},
      v:control.v,w:control.w,state:control.debug.state,reason:control.debug.reason,
      follow:{enabled:$('follow').checked,debug:{...control.debug},config:{...followController.config},
        applied_v:drive.v,applied_w:drive.w},
      collision_risk:collisionRisk(truth),
      target_truth:truth,people:world.people.map(p=>({track_id:p.id,x:p.x,z:p.z,height:p.height,
        bbox:boxes.get(p.id)??null,truth:targetTruth(p,projections.get(p.id))}))});
    $('recordInfo').textContent=records.length+' frames recorded · '+(records.length/30).toFixed(1)+' s';
  }
  plotSamples.push({time:frame/30,v:control.v,w:control.w,distance:latest?.state?.distance_m,
    truth:truth?.forward});
  if (plotSamples.length>300) plotSamples.shift();
  drawPlot();
}

function collisionRisk(truth) {
  return !!truth && Math.hypot(truth.forward,truth.lateral)<followController.config.collision_risk_m;
}

function drawPlot() {
  const context=$('controlPlot').getContext('2d');
  const w=$('controlPlot').width,h=$('controlPlot').height;
  context.fillStyle='#0c1721';context.fillRect(0,0,w,h);
  context.font='10px sans-serif';context.lineWidth=1;
  const speedScale=Math.max(followController.config.v_fwd_max,
    followController.config.v_rev_max,followController.config.w_max,Number.EPSILON);
  const distanceScale=Math.max(3,...plotSamples.map(p=>Math.max(p.distance??0,p.truth??0)));
  context.fillStyle='#9bb4c6';
  context.fillText('v m/s · w rad/s',8,14);
  context.fillText('distance m · 0 to '+distanceScale.toFixed(1),8,100);
  context.strokeStyle='#324656';context.beginPath();
  context.moveTo(0,50);context.lineTo(w,50);context.moveTo(0,155);context.lineTo(w,155);context.stroke();
  for (const [key,color] of [['v','#67e0af'],['w','#ed82b2'],['distance','#7cdde7'],['truth','#ffcc80']]) {
    context.strokeStyle=color;context.beginPath();
    let drawing=false;
    plotSamples.forEach((p,i)=>{
      const value=p[key];
      if (!Number.isFinite(value)) { drawing=false;return; }
      const x=w-(plotSamples.length-1-i)*w/300;
      const y=key==='v'||key==='w'?50-value/speedScale*30:165-value/distanceScale*55;
      if (drawing) context.lineTo(x,y);else context.moveTo(x,y);
      drawing=true;
    });
    context.stroke();
  }
}

function drawOverlay() {
  ctx.clearRect(0,0,width,height);
  ctx.font='12px "Segoe UI", sans-serif';
  for (const person of world.people) {
    const box=boxes.get(person.id);
    if (!box) continue;
    const selected=person.id===world.target;
    ctx.strokeStyle=selected?'#ffd28b':'#65cde6'; ctx.lineWidth=selected?2.5:1;
    ctx.strokeRect(box[0],box[1],box[2]-box[0],box[3]-box[1]);
    const text='ID '+person.id+(selected?' · TARGET':'');
    const labelY=Math.max(16,box[1]);
    ctx.fillStyle=selected?'#ffce85':'#86dfef';
    ctx.fillRect(box[0],labelY-16,ctx.measureText(text).width+12,18);
    ctx.fillStyle='#10202b'; ctx.fillText(text,box[0]+6,labelY-3);
  }
  const state=latest?.state;
  ctx.setLineDash([3,6]); ctx.strokeStyle='#ffffff70'; ctx.lineWidth=1;
  ctx.beginPath(); ctx.moveTo(width/2,0); ctx.lineTo(width/2,height); ctx.stroke(); ctx.setLineDash([]);
  if (state) {
    const [x1,y1,x2,y2]=state.box;
    ctx.strokeStyle='#55ffab'; ctx.lineWidth=2;
    ctx.strokeRect(x1,y1,x2-x1,y2-y1);
    if (state.p_raw) {
      ctx.strokeStyle='#ffce85'; ctx.beginPath(); ctx.arc(...state.p_raw,6,0,Math.PI*2); ctx.stroke();
      const [x,y]=state.p_smoothed;
      ctx.strokeStyle='#7cecff'; ctx.beginPath();
      ctx.moveTo(x-8,y); ctx.lineTo(x+8,y); ctx.moveTo(x,y-8); ctx.lineTo(x,y+8); ctx.stroke();
    }
  }
  // Ground-truth lines use Three.js projection of real world coordinates only.
  for (const distance of [1,2]) {
    const robot=world.robot;
    const point=new THREE.Vector3(robot.x-Math.sin(robot.yaw)*distance,0,
      robot.z-Math.cos(robot.yaw)*distance);
    const row=projectPoint(point,camera,width,height).y;
    ctx.setLineDash([5,7]); ctx.strokeStyle='#f784bd'; ctx.lineWidth=1.5;
    ctx.beginPath(); ctx.moveTo(0,row); ctx.lineTo(width,row); ctx.stroke(); ctx.setLineDash([]);
    if (row>=0 && row<=height) {
      ctx.fillStyle='#311b36cc'; ctx.fillRect(width-87,row-18,85,16);
      ctx.fillStyle='#ffc5e2'; ctx.fillText('TRUE '+distance+' m',width-82,row-6);
    }
  }
}

function mapPixel(x,z) {
  return [(x-world.robot.x+10)*14,(z-world.robot.z+12)*14];
}
function drawMap() {
  map.clearRect(0,0,280,224); map.fillStyle='#0c1721'; map.fillRect(0,0,280,224);
  map.strokeStyle='#243543'; map.lineWidth=1;
  for (let x=0;x<=280;x+=28) { map.beginPath();map.moveTo(x,0);map.lineTo(x,224);map.stroke(); }
  for (let y=0;y<=224;y+=28) { map.beginPath();map.moveTo(0,y);map.lineTo(280,y);map.stroke(); }
  const robot=world.robot;
  function point(forward,lateral) {
    return mapPixel(robot.x-Math.sin(robot.yaw)*forward+Math.cos(robot.yaw)*lateral,
      robot.z-Math.cos(robot.yaw)*forward-Math.sin(robot.yaw)*lateral);
  }
  const half=Math.tan(truthConfig.horizontal_fov_deg*Math.PI/360);
  function polygon(points,fill,stroke) {
    map.beginPath(); points.forEach((p,i)=>i?map.lineTo(...p):map.moveTo(...p));map.closePath();
    map.fillStyle=fill;map.fill();map.strokeStyle=stroke;map.stroke();
  }
  polygon([point(0,0),point(9,-9*half),point(9,9*half)],'#5ab0c41b','#487487');
  polygon([point(1,-half),point(2,-2*half),point(2,2*half),point(1,half)],'#ed82b228','#cc78a5');
  if (latest?.state?.box) {
    const [left,top,right,bottom]=latest.state.box;
    const groundPlane=new THREE.Plane(new THREE.Vector3(0,1,0),0);
    const ray=new THREE.Raycaster();
    const corners=[[left,top],[right,top],[right,bottom],[left,bottom]].map(([u,v])=>{
      ray.setFromCamera(new THREE.Vector2(u/width*2-1,1-v/height*2),camera);
      return ray.ray.intersectPlane(groundPlane,new THREE.Vector3());
    });
    if (corners.every(Boolean)) {
      polygon(corners.map(p=>mapPixel(p.x,p.z)),'#62d9a82a','#64cfab');
    }
  }
  for (const person of world.people) {
    const [x,y]=mapPixel(person.x,person.z);
    map.fillStyle=person.id===world.target?'#ffce85':'#78acbc';
    map.beginPath();map.arc(x,y,person.id===world.target?6:4,0,Math.PI*2);map.fill();
    map.font='10px sans-serif';map.fillText(person.id,x+8,y+3);
  }
  polygon([point(.4,0),point(-.15,-.2),point(-.15,.2)],'#dceef5','#dceef5');
}

function drawTelemetry() {
  const state=latest?.state;
  const person=world.people.find(p=>p.id===world.target);
  const truth=latest?.truth ?? targetTruth(person,projections.get(world.target));
  const fmt=(value,unit='m')=>Number.isFinite(value)?value.toFixed(3)+' '+unit:'—';
  $('clock').textContent=(frame/30).toFixed(2)+' s · fixed 30 Hz';
  $('zone').textContent=state ? (state.zone==='OFF_CENTER'?'OFF_CENTER ('+latest.side+')':state.zone??'LOST') :
    socket?.readyState===WebSocket.OPEN?'WAITING':'OFFLINE';
  $('zone').style.color=state?.zone==='IN_BOX'?'#67e0af':'#ffce85';
  $('sampleAge').textContent=latest?latest.age_ms.toFixed(0)+' ms latency':'—';
  $('truthDistance').textContent=fmt(truth?.forward);
  $('estimatedDistance').textContent=fmt(state?.distance_m);
  $('distanceError').textContent=fmt(Number.isFinite(state?.distance_m)&&truth?state.distance_m-truth.forward:null);
  $('truthLateral').textContent=fmt(truth?.root_lateral);
  $('estimatedLateral').textContent=fmt(latest?.estimated_lateral_m);
  $('lateralError').textContent=fmt(Number.isFinite(latest?.estimated_lateral_m)&&truth?
    latest.estimated_lateral_m-truth.root_lateral:null);
  $('heading').textContent=state?.heading_error_deg==null?'—':
    state.heading_error_px.toFixed(1)+' px / '+state.heading_error_deg.toFixed(1)+'°';
  $('range').textContent=fmt(state?.range_error_px,'px');
  $('visible').textContent=truth?(Math.max(0,truth.visible_fraction)*100).toFixed(1)+'%':'—';
  $('flags').textContent='Flags '+(state?Object.entries(state.flags).filter(([,v])=>v).map(([k])=>k).join(', ')||'none':'—');
  $('identity').textContent=world.target==null?'No target selected':
    'Target '+world.target+' · track '+(latest?.track_id??'—');
  $('controllerState').textContent=control.debug.state;
  $('controllerReason').textContent=control.debug.reason;
  $('controllerReason').title=control.debug.reason;
  $('controllerCommand').textContent='v '+control.v.toFixed(3)+' m/s · w '+control.w.toFixed(3)+' rad/s';
  $('controllerApplied').textContent='Applied v '+appliedDrive.v.toFixed(3)+' · w '+appliedDrive.w.toFixed(3);
  $('reverseBudget').textContent='Reverse '+control.debug.reverse_distance_m.toFixed(3)+' / '+
    followController.config.max_reverse_dist_m+' m · '+control.debug.reverse_time_s.toFixed(2)+' / '+
    followController.config.max_reverse_time_s+' s';
  const risk=collisionRisk(targetTruth(person,projections.get(world.target)));
  $('collisionRisk').textContent=risk?'COLLISION RISK · ground truth':'Collision risk — clear';
  $('collisionRisk').classList.toggle('risk',risk);
  $('stats').textContent=stats.n ? stats.n+' valid samples\nBias '+(stats.sum/stats.n).toFixed(3)+
    ' m · MAE '+(stats.absolute/stats.n).toFixed(3)+' m\nRMSE '+Math.sqrt(stats.squared/stats.n).toFixed(3)+' m' :
    '0 valid samples';
}

$('overlay').onclick=event=>{
  const rect=event.currentTarget.getBoundingClientRect();
  const x=(event.clientX-rect.left)*width/rect.width, y=(event.clientY-rect.top)*height/rect.height;
  const ray=new THREE.Raycaster();
  ray.setFromCamera(new THREE.Vector2(x/width*2-1,1-y/height*2),camera);
  const hit=ray.intersectObjects(world.people.map(p=>p.mesh),true).find(intersection=>
    world.people.some(p=>p.mesh===intersection.object.parent && boxes.has(p.id)));
  if (hit) {
    selectTarget(world.people.find(p=>p.mesh===hit.object.parent).id);
    return;
  }
  const candidates=[...boxes].filter(([,b])=>x>=b[0]&&x<=b[2]&&y>=b[1]&&y<=b[3]);
  candidates.sort((a,b)=>world.people.find(p=>p.id===a[0]).mesh.position.distanceTo(camera.position)-
    world.people.find(p=>p.id===b[0]).mesh.position.distanceTo(camera.position));
  if (candidates.length) selectTarget(candidates[0][0]);
};
$('minimap').onclick=event=>{
  const rect=event.currentTarget.getBoundingClientRect();
  const x=(event.clientX-rect.left)*280/rect.width, y=(event.clientY-rect.top)*224/rect.height;
  const nearest=world.people.map(p=>({id:p.id,d:Math.hypot(...mapPixel(p.x,p.z).map((v,i)=>v-[x,y][i]))}))
    .sort((a,b)=>a.d-b.d)[0];
  if (nearest.d<14) selectTarget(nearest.id);
};

function stopRecording() {
  recording=false; $('record').textContent='Start recording';
  const basename='sim-'+world.seed+'-'+Date.now();
  downloadJsonl($('download'),records,basename+'.jsonl');
  downloadJsonl($('downloadTruth'),truthRecords,basename+'.truth.jsonl');
}
$('record').onclick=()=>{
  if (recording) { stopRecording(); return; }
  recording=true; records=[]; truthRecords=[];
  $('record').textContent='Stop recording';
  $('download').hidden=true; $('downloadTruth').hidden=true;
};

let previous=performance.now(), accumulator=0;
function loop(now) {
  accumulator+=Math.min((now-previous)/1000,.25); previous=now;
  while (accumulator>=1/30) {
    if (!paused) advance();
    accumulator-=1/30;
  }
  requestAnimationFrame(loop);
}
refresh();
requestAnimationFrame(loop);
