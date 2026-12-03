/** JSON-lines adapter for closed-loop Python tests using the actual JS controller. */
import {createInterface} from 'node:readline';
import {FollowController,CONVERGENCE_PRESET,ActuatorModel} from '../follow_stub.js';
let controller=new FollowController();
let actuator=new ActuatorModel(controller.config);
for await (const line of createInterface({input:process.stdin})) {
  const input=JSON.parse(line);
  if (input.profile || input.config) {
    controller=new FollowController({
      ...(input.profile==='convergence'?CONVERGENCE_PRESET:{}),...input.config,
    });
    actuator=new ActuatorModel(controller.config);
  }
  controller.setRearClearance({ok:input.rear_ok ?? true,reason:'test rear sensor'});
  const command=controller.update(input.state,input.dt);
  const applied=actuator.update(command,input.dt,command.debug.safe_stop);
  controller.observeAppliedVelocity(applied.v);
  console.log(JSON.stringify({...command,applied_v:applied.v,applied_w:applied.w}));
}
