/** Produce measurements from the actual humanoid meshes for Python integration tests/report. */
import * as THREE from './node_modules/three/build/three.module.js';
import {World,animatePerson} from './world.js';
import {makeCamera,projectBody,relativeGround,projectPoint} from './projection.js';
import {readFileSync} from 'node:fs';

const config=JSON.parse(readFileSync(new URL('defaults.json',import.meta.url),'utf8'));
const [width,height]=config.fallback_size;
const camera=makeCamera({...config,width,height},{x:0,z:0,yaw:0});
const person=new World(42).people[0];
person.height=1.7;
person.mesh.scale.setScalar(person.height/1.72);
person.x=0;person.yaw=0;person.moving=false;
const measurements=[];
for (const distance of [.5,.75,1,1.5,2,3]) {
  person.z=-distance;animatePerson(person);
  const projection=projectBody(person.mesh,camera,width,height);
  const raw=projection.raw;
  const visible=Math.max(0,Math.min(height,raw[3])-Math.max(0,raw[1]))/(raw[3]-raw[1]);
  measurements.push({distance,foot_row:raw[3],visible_fraction:visible,
    true_foot_forward:relativeGround(projection.foot,{x:0,z:0,yaw:0}).forward,
    bbox:projection.detection?.bbox ?? null});
}
person.x=.55;person.z=-1.5;animatePerson(person);
const lateral=projectBody(person.mesh,camera,width,height);
const result={measurements,lateral:{bbox:lateral.detection?.bbox,
  root_forward:1.5,root_lateral:.55}};
if (process.argv.includes('--ground-test')) {
  result.ground_rows=[1,2].map(d=>projectPoint(new THREE.Vector3(0,0,-d),camera,width,height).y);
}
console.log(JSON.stringify(result));
