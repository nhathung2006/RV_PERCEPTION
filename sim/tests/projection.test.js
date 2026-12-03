import test from 'node:test';
import assert from 'node:assert/strict';
import * as THREE from '../node_modules/three/build/three.module.js';
import { makeCamera, projectPoint, vfov, clipDetection, toLetterbox, projectBody } from '../projection.js';
import { World } from '../world.js';
import { FollowController } from '../follow_stub.js';

const config = { width: 640, height: 480, horizontal_fov_deg: 50,
  camera_height_m: .25, pitch_deg: 0 };
const near = (a, b) => assert.ok(Math.abs(a-b) < 1e-7, a + ' != ' + b);

test('hFOV converts to vFOV for exact pinhole image dimensions', () => {
  near(vfov(50, 640, 480), 38.55260281805282);
});
test('independent Three camera ground projection matches v(d) including pitch', () => {
  for (const pitch of [0, 7, -4]) {
    const cfg = {...config, pitch_deg: pitch};
    const camera = makeCamera(cfg, {x:0, z:0, yaw:0});
    for (const d of [1, 2]) {
      const pixel = projectPoint(new THREE.Vector3(0, 0, -d), camera, 640, 480);
      const fy = 320 / Math.tan(25*Math.PI/180);
      near(pixel.y, 240 + fy*Math.tan(Math.atan(.25/d)-pitch*Math.PI/180));
    }
  }
});
test('visibility threshold uses clipped height, rejects off-screen boxes', () => {
  assert.equal(clipDetection([200, -700, 300, 200], 640, 480), null);
  assert.ok(clipDetection([200, -700, 300, 300], 640, 480));
  assert.equal(clipDetection([700, 100, 800, 400], 640, 480), null);
  assert.deepEqual(clipDetection([-10, -100, 100, 400], 640, 480).bbox, [0, 0, 100, 400]);
});
test('letterbox reverses exactly with rounded resize metadata', () => {
  for (const [w,h] of [[640,480],[642,358]]) {
    const box = [100,70,240,300];
    const {bbox, resized, padding} = toLetterbox(box,w,h);
    near((bbox[0]-padding[0])*w/resized[0],box[0]);
    near((bbox[3]-padding[1])*h/resized[1],box[3]);
  }
});
test('seeded crowd remains deterministic with fixed 30 Hz steps', () => {
  const a = new World(12), b = new World(12);
  for (let i=0;i<300;i++) { a.step(1/30); b.step(1/30); }
  assert.deepEqual(a.people.map(p=>[p.x,p.z,p.phase]),b.people.map(p=>[p.x,p.z,p.phase]));
  assert.ok(a.people.every(p=>p.speed>=.4 && p.speed<=1.4 && p.height>=1.5 && p.height<=1.95));
});
test('follow test stub tracks heading in every visible zone', () => {
  for (const zone of ['FAR','IN_BOX','TOO_NEAR','OFF_CENTER']) {
    const command=new FollowController().update({zone,heading_error_deg:10,
      range_error_px:0,flags:{}},1/30);
    assert.ok(command.w<0);
  }
});
test('projected close humanoid is naturally clipped and follows its shoe vertices', () => {
  const world=new World(42);
  world.setPreset('still',1.5);world.step(0);
  const person=world.people[0];
  const camera=makeCamera(config,world.robot);
  const projected=projectBody(person.mesh,camera,640,480);
  assert.ok(projected.raw[1]<0);
  assert.equal(projected.detection.bbox[1],0);
  const foot=projectPoint(projected.foot,camera,640,480);
  near(foot.y,projected.raw[3]);
  world.setPreset('still',.4);world.step(0);
  assert.equal(projectBody(person.mesh,camera,640,480).detection,null);
});
test('clearing the selection keeps a standing scenario actor still', () => {
  const world=new World(42);
  world.setPreset('still',1.5);world.step(0);
  world.target=null;
  world.step(1/30);
  near(world.people[0].x,0);near(world.people[0].z,-1.5);
});
