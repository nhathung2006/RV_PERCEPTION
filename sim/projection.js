import * as THREE from './node_modules/three/build/three.module.js';

export function vfov(hfov, width, height) {
  return 2 * Math.atan(Math.tan(THREE.MathUtils.degToRad(hfov / 2)) * height / width) * 180 / Math.PI;
}

export function makeCamera(config, robot) {
  const camera = new THREE.PerspectiveCamera(
    vfov(config.horizontal_fov_deg, config.width, config.height),
    config.width / config.height, .02, 100);
  camera.position.set(robot.x, config.camera_height_m, robot.z);
  camera.rotation.order = 'YXZ';
  camera.rotation.set(-THREE.MathUtils.degToRad(config.pitch_deg), robot.yaw, 0);
  camera.updateMatrixWorld(true);
  return camera;
}

export function projectPoint(point, camera, width, height) {
  const p = point.clone().project(camera);
  return {x: (p.x + 1) * width / 2, y: (1 - p.y) * height / 2};
}

export function clipDetection(raw, width, height) {
  const [x1, y1, x2, y2] = raw;
  const bbox = [Math.max(0,x1), Math.max(0,y1), Math.min(width,x2), Math.min(height,y2)];
  const visible = (bbox[3] - bbox[1]) / (y2-y1);
  if (bbox[2] <= bbox[0] || bbox[3] <= bbox[1] || !Number.isFinite(visible) || visible < .30) return null;
  return {bbox, visible_fraction: visible};
}

export function toLetterbox(box, width, height) {
  const scale = Math.min(320/width,320/height);
  const resized = [Math.round(width*scale), Math.round(height*scale)];
  const padding = [Math.floor((320-resized[0])/2), Math.floor((320-resized[1])/2)];
  return {bbox: box.map((n,i)=>n*resized[i%2]/[width,height][i%2]+padding[i%2]),
    resized, padding};
}

/** Project actual mesh vertices, including triangle intersections with the near plane. */
export function projectBody(group, camera, width, height) {
  group.updateMatrixWorld(true);
  const points = [];
  const inverse = camera.matrixWorldInverse;
  let foot = null;
  let footRow = -Infinity;
  group.traverse(mesh => {
    if (!mesh.isMesh) return;
    const position = mesh.geometry.attributes.position;
    const index = mesh.geometry.index;
    const matrix = new THREE.Matrix4().multiplyMatrices(inverse, mesh.matrixWorld);
    const count = index ? index.count : position.count;
    for (let i=0; i<count; i+=3) {
      const triangle = [0,1,2].map(j=>new THREE.Vector3().fromBufferAttribute(
        position, index ? index.getX(i+j) : i+j).applyMatrix4(matrix));
      for (let j=0; j<3; j++) {
        const a = triangle[j], b = triangle[(j+1)%3];
        if (a.z <= -camera.near) points.push(a);
        if ((a.z < -camera.near) !== (b.z < -camera.near)) {
          const t = (-camera.near-a.z)/(b.z-a.z);
          points.push(a.clone().lerp(b,t));
        }
      }
    }
    if (mesh.userData.shoe) {
      for (let i=0;i<position.count;i++) {
        const world = new THREE.Vector3().fromBufferAttribute(position,i).applyMatrix4(mesh.matrixWorld);
        const local = world.clone().applyMatrix4(inverse);
        if (local.z >= -camera.near) continue;
        const screen = projectPoint(world,camera,width,height);
        if (screen.y > footRow) { footRow=screen.y; foot=world; }
      }
    }
  });
  if (!points.length) return null;
  let x1=Infinity, y1=Infinity, x2=-Infinity, y2=-Infinity;
  for (const point of points) {
    const p = point.clone().applyMatrix4(camera.projectionMatrix);
    const x = (p.x+1)*width/2, y = (1-p.y)*height/2;
    x1=Math.min(x1,x); x2=Math.max(x2,x);
    y1=Math.min(y1,y); y2=Math.max(y2,y);
  }
  const raw = [x1,y1,x2,y2];
  return {raw, detection: clipDetection(raw,width,height), foot};
}

export function relativeGround(point, robot) {
  const dx=point.x-robot.x, dz=point.z-robot.z;
  return {forward: -dx*Math.sin(robot.yaw)-dz*Math.cos(robot.yaw),
    lateral: dx*Math.cos(robot.yaw)-dz*Math.sin(robot.yaw)};
}
