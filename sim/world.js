import * as THREE from './node_modules/three/build/three.module.js';

export class Random {
  constructor(seed) { this.state=seed>>>0; }
  next() {
    this.state=(Math.imul(this.state,1664525)+1013904223)>>>0;
    return this.state/4294967296;
  }
  between(a,b) { return a+(b-a)*this.next(); }
}

const colors = [0xf4b860,0x58b7c2,0xbc8fdf,0xe78d83,0x8dc58e,0x699fe0];
const up = new THREE.Vector3(0,1,0);

function humanoid(height, color) {
  const group = new THREE.Group();
  const skin = new THREE.MeshStandardMaterial({color:0xd9aa88,roughness:.85});
  const shirt = new THREE.MeshStandardMaterial({color,roughness:.9});
  const trousers = new THREE.MeshStandardMaterial({color:0x304050,roughness:.9});
  const shoes = new THREE.MeshStandardMaterial({color:0x172331,roughness:.8});
  const parts = {};
  function add(name,geometry,material) {
    const mesh=new THREE.Mesh(geometry,material);
    group.add(mesh); parts[name]=mesh; return mesh;
  }
  add('body',new THREE.CylinderGeometry(.17,.14,.51,10),shirt).position.y=1.17;
  add('head',new THREE.SphereGeometry(.12,12,10),skin).position.y=1.60;
  add('neck',new THREE.CylinderGeometry(.055,.055,.12,8),skin).position.y=1.45;
  for (const side of ['left','right']) {
    for (const part of ['thigh','shin','upperArm','forearm']) {
      add(side+part,new THREE.CylinderGeometry(part.includes('Arm')?.045:.06,
        part==='shin'?.045:.055,1,8),part.includes('Arm')?shirt:part==='forearm'?skin:trousers);
    }
    const shoe=add(side+'shoe',new THREE.BoxGeometry(.13,.08,.24),shoes);
    shoe.userData.shoe=true;
  }
  group.scale.setScalar(height/1.72);
  group.userData.parts=parts;
  return group;
}

function bone(mesh,start,end) {
  mesh.position.copy(start).add(end).multiplyScalar(.5);
  const direction=end.clone().sub(start);
  mesh.scale.y=direction.length();
  mesh.quaternion.setFromUnitVectors(up,direction.normalize());
}

export function animatePerson(person) {
  const parts=person.mesh.userData.parts;
  const stride=person.moving ? Math.sin(person.phase) : 0;
  for (const [side,sign] of [['left',-1],['right',1]]) {
    const swing=stride*sign;
    const foot=new THREE.Vector3(sign*.105, .04+Math.max(0,swing)*.07, swing*.14+.035);
    parts[side+'shoe'].position.copy(foot);
    const hip=new THREE.Vector3(sign*.105,.91,0);
    const knee=new THREE.Vector3(sign*.105,.51+Math.max(0,swing)*.04,swing*.07+.06);
    bone(parts[side+'thigh'],hip,knee);
    bone(parts[side+'shin'],knee,foot.clone().add(new THREE.Vector3(0,.05,0)));
    const shoulder=new THREE.Vector3(sign*.20,1.36,0);
    const elbow=new THREE.Vector3(sign*.23,1.10,-swing*.13);
    const hand=new THREE.Vector3(sign*.24,.88,-swing*.23);
    bone(parts[side+'upperArm'],shoulder,elbow);
    bone(parts[side+'forearm'],elbow,hand);
  }
  person.mesh.position.set(person.x,0,person.z);
  person.mesh.rotation.y=person.yaw;
  person.mesh.updateMatrixWorld(true);
}

export class World {
  constructor(seed=42) { this.reset(seed); }
  reset(seed=42) {
    this.seed=seed; this.rng=new Random(seed); this.time=0;
    this.robot={x:0,z:0,yaw:0};
    this.preset='random'; this.distance=1.5; this.target=1;
    this.people=Array.from({length:6},(_,i)=>{
      const height=this.rng.between(1.5,1.95);
      const person={id:i+1,height,speed:this.rng.between(.4,1.4),
        x:i===0?0:(i%2?1:-1)*(1+i*.3),z:-1.5-i*.65,yaw:0,
        waypoint:[this.rng.between(-5,5),this.rng.between(-8,-1)],
        phase:this.rng.between(0,Math.PI*2),moving:false,mesh:humanoid(height,colors[i])};
      animatePerson(person); return person;
    });
  }
  setPreset(preset,distance=this.distance) {
    this.preset=preset; this.distance=distance; this.time=0;
    this.scriptedTarget=this.target ?? this.scriptedTarget ?? 1;
    this.anchor={...this.robot};
  }
  step(dt, drive={v:0,w:0}) {
    this.time+=dt;
    this.robot.yaw+=drive.w*dt;
    this.robot.x-=Math.sin(this.robot.yaw)*drive.v*dt;
    this.robot.z-=Math.cos(this.robot.yaw)*drive.v*dt;
    const scriptedTarget=this.target ?? this.scriptedTarget ?? 1;
    this.scriptedTarget=scriptedTarget;
    const velocities=this.people.map(person=>{
      if (person.id===scriptedTarget && this.preset!=='random') return null;
      let dx=person.waypoint[0]-person.x, dz=person.waypoint[1]-person.z;
      if (Math.hypot(dx,dz)<.25) {
        person.waypoint=[this.rng.between(-5,5),this.rng.between(-8,-.8)];
        dx=person.waypoint[0]-person.x; dz=person.waypoint[1]-person.z;
      }
      const length=Math.hypot(dx,dz);
      let vx=dx/length, vz=dz/length;
      for (const other of this.people) {
        if (other===person) continue;
        const ax=person.x-other.x, az=person.z-other.z, distance=Math.hypot(ax,az);
        if (distance<.65 && distance>.001) {
          vx+=ax/distance*(.65-distance)*3;
          vz+=az/distance*(.65-distance)*3;
        }
      }
      const norm=Math.hypot(vx,vz)||1;
      return {x:vx/norm*person.speed,z:vz/norm*person.speed};
    });
    this.people.forEach((person,i)=>{
      const velocity=velocities[i];
      if (velocity) {
        person.x+=velocity.x*dt; person.z+=velocity.z*dt;
        person.yaw=Math.atan2(velocity.x,velocity.z); person.moving=true;
      } else {
        const anchor=this.anchor||{x:0,z:0,yaw:0};
        const phase=this.time%12;
        const forward=this.preset==='away'?1+Math.min(phase,12-phase)*.65:this.preset==='crossing'?2.2:this.distance;
        const lateral=this.preset==='crossing'?Math.sin(this.time*.6)*2:0;
        person.x=anchor.x-Math.sin(anchor.yaw)*forward+Math.cos(anchor.yaw)*lateral;
        person.z=anchor.z-Math.cos(anchor.yaw)*forward-Math.sin(anchor.yaw)*lateral;
        person.yaw=this.preset==='crossing'?Math.PI/2:0;
        person.moving=this.preset!=='still';
      }
      if (person.moving) person.phase+=dt*person.speed*6;
      animatePerson(person);
    });
  }
}
