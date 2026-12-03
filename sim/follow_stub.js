/**
 * TEST STUB. The real controller owner will replace this file.
 * update(TargetState, dt) returns {v, w, debug}. v is m/s, w is rad/s.
 * Positive v moves forward, positive w turns LEFT. All tuning is in config.
 */
export const FOLLOW_DEFAULTS = Object.freeze({
  k_w: 1.5, w_max: 1.0, heading_deadband_deg: 2,
  k_v: .6, v_fwd_max: 1.0, v_min_move: .1, v_far_fallback: .4,
  heading_slow_deg: 30, turn_in_place_deg: 25, far_ramp_px: 20, far_stop_inset_px: 0,
  side_clip_factor: .5,
  d_near: 1.0, d_far: 2.0,
  reverse_enabled: true, reverse_enter_px: 5, reverse_exit_px: -10,
  reverse_confirm_s: .15, k_r: .5, v_rev_min: .05, v_rev_max: .25,
  v_rev_clipped: .2, max_reverse_dist_m: 1.0, max_reverse_time_s: 4.0,
  budget_reset_s: 1.0, direction_change_dwell_s: .3,
  rear_clearance_m: .5, rear_person_radius_m: .25,
  collision_risk_m: .4, reverse_turn_scale: .5,
  cmd_timeout_s: .3, a_fwd: 1.0, a_rev: .5, alpha_max: 3.0, a_brake: 2.0,
  actuator_lag_s: 0, command_delay_s: 0, stopped_speed_mps: .001,
});
/** Explicit opt-in experiment agreed for closed-loop convergence inside the band. */
export const CONVERGENCE_PRESET = Object.freeze({
  ...FOLLOW_DEFAULTS, max_reverse_time_s: 6, far_stop_inset_px: 7,
});

const clamp = (value, lo, hi) => Math.max(lo, Math.min(hi, value));
const approach = (value, target, step) => value + clamp(target-value, -step, step);

export function validateFollowConfig(config) {
  for (const [key, value] of Object.entries(config)) {
    if (!(key in FOLLOW_DEFAULTS)) throw new Error('Unknown follow parameter '+key);
    if (key==='reverse_enabled') {
      if (typeof value!=='boolean') throw new Error('reverse_enabled must be boolean');
    } else if (!Number.isFinite(value)) throw new Error(key+' must be finite');
  }
  const signed = new Set(['reverse_exit_px']);
  for (const [key,value] of Object.entries(config)) {
    if (typeof value==='number' && !signed.has(key) && value<0) throw new Error(key+' must be nonnegative');
  }
  if (config.reverse_exit_px>=config.reverse_enter_px ||
      config.v_rev_min>config.v_rev_max || config.v_rev_clipped>config.v_rev_max ||
      config.v_min_move>config.v_fwd_max || config.d_near>=config.d_far ||
      config.reverse_turn_scale>1 || config.side_clip_factor>1) throw new Error('Inconsistent follow limits');
  for (const key of ['d_near','far_ramp_px','heading_slow_deg','cmd_timeout_s',
    'a_fwd','a_rev','a_brake','alpha_max','max_reverse_dist_m','max_reverse_time_s']) {
    if (config[key]<=0) throw new Error(key+' must be positive');
  }
}

/** Simulator rear half-disc sensor. Walls are world-axis-aligned rectangles. */
export function rearClearance(robot, people, walls, config) {
  const forward = (x,z) => -(x-robot.x)*Math.sin(robot.yaw)-(z-robot.z)*Math.cos(robot.yaw);
  const behind = (x,z) => {
    const dx=x-robot.x, dz=z-robot.z;
    return -dx*Math.sin(robot.yaw)-dz*Math.cos(robot.yaw)<=0;
  };
  for (const person of people) {
    if (behind(person.x,person.z) && Math.hypot(person.x-robot.x,person.z-robot.z) <
        config.rear_clearance_m+config.rear_person_radius_m) {
      return {ok:false,reason:'person '+person.id+' behind'};
    }
  }
  for (const wall of walls) {
    const rectangle=[[wall.x1,wall.z1],[wall.x2,wall.z1],[wall.x2,wall.z2],[wall.x1,wall.z2]];
    const rearPolygon=[];
    for (let i=0;i<rectangle.length;i++) {
      const a=rectangle[i], b=rectangle[(i+1)%rectangle.length];
      const fa=forward(...a), fb=forward(...b);
      if (fa<=0) rearPolygon.push(a);
      if ((fa<0)!==(fb<0)) {
        const t=fa/(fa-fb);
        rearPolygon.push([a[0]+t*(b[0]-a[0]),a[1]+t*(b[1]-a[1])]);
      }
    }
    const close=rearPolygon.some((a,i)=>{
      const b=rearPolygon[(i+1)%rearPolygon.length];
      const dx=b[0]-a[0],dz=b[1]-a[1];
      const length=dx*dx+dz*dz;
      const t=length ? clamp(((robot.x-a[0])*dx+(robot.z-a[1])*dz)/length,0,1) : 0;
      return Math.hypot(a[0]+t*dx-robot.x,a[1]+t*dz-robot.z)<config.rear_clearance_m;
    });
    if (close || (robot.x>=wall.x1 && robot.x<=wall.x2 && robot.z>=wall.z1 && robot.z<=wall.z2)) {
      return {ok:false,reason:'rear wall blocked'};
    }
  }
  return {ok:true,reason:'rear clearance OK'};
}

export class FollowController {
  constructor(config={}) {
    this.config={...FOLLOW_DEFAULTS,...config};
    validateFollowConfig(this.config);
    this.reset();
  }
  reset() {
    this.v=0; this.w=0; this.appliedV=0; this.time=0;
    this.mode='SAFE_STOP'; this.reason='waiting for TargetState';
    this.lastSample=null; this.lastReceived=-Infinity;
    this.confirm=0; this.clearTime=0; this.holdTime=0; this.mustDwell=false;
    this.nearStarted=null;
    this.reverseDistance=0; this.reverseTime=0; this.budgetExhausted=false;
    this.rear={ok:false,reason:'rear clearance not checked'};
  }
  setRearClearance(result) { this.rear=result; }
  stop(reason='test stub disabled') { return this._safe(reason); }
  /** Account for actual simulator motion when actuator lag/delay is enabled. */
  observeAppliedVelocity(v) { this.appliedV=v; }
  _hold(reason) {
    if (this.mode==='REVERSE' || this.appliedV < -this.config.stopped_speed_mps) this.mustDwell=true;
    if (this.mode!=='HOLD') this.holdTime=0;
    this.mode='HOLD'; this.reason=reason;
  }
  _safe(reason) {
    if (this.mode==='REVERSE' || this.appliedV < -this.config.stopped_speed_mps) this.mustDwell=true;
    this.mode='SAFE_STOP'; this.reason=reason; this.confirm=0; this.nearStarted=null;
    this.holdTime=0; this.clearTime=0;
    this.v=0; this.w=0; this.appliedV=0;
    return this._result(0,0,null);
  }
  _result(desiredV, desiredW, bottomOffset) {
    const stopped=this.mode==='SAFE_STOP';
    const displayState=this.mode==='FOLLOW' && desiredV===0 && desiredW!==0 ?
      'ROTATE_ONLY' : this.mode;
    return {v:this.v,w:this.w,debug:{
      state:displayState,reason:this.reason,desired_v:desiredV,desired_w:desiredW,
      reverse_distance_m:this.reverseDistance,reverse_time_s:this.reverseTime,
      budget_exhausted:this.budgetExhausted,confirm_s:this.confirm,
      hold_s:this.holdTime,bottom_offset_px:bottomOffset,
      sample_age_s:this.time-this.lastReceived,rear_clearance_ok:this.rear.ok,
      rear_reason:this.rear.reason,safe_stop:stopped,
    }};
  }
  update(state, dt) {
    if (!Number.isFinite(dt) || dt<=0) throw new Error('dt must be positive seconds');
    const c=this.config;
    this.time+=dt;
    // A new object is a newly received sample. Reuse its reference between replies.
    const fresh=state && state!==this.lastSample;
    if (fresh) {
      this.lastSample=state; this.lastReceived=this.time;
    }
    this.reverseDistance+=Math.max(0,-this.appliedV)*dt;
    if (this.mode==='REVERSE' || this.appliedV < -c.stopped_speed_mps) this.reverseTime+=dt;
    if (this.reverseDistance>=c.max_reverse_dist_m || this.reverseTime>=c.max_reverse_time_s) {
      this.budgetExhausted=true;
    }
    if (!state) return this._safe('no TargetState');
    if (state.flags?.target_lost) return this._safe('target lost');
    if (state.flags?.stale) return this._safe('stale TargetState');
    if (this.time-this.lastReceived>c.cmd_timeout_s) return this._safe('command timeout');
    if (!Number.isFinite(state.heading_error_deg) ||
        !['FAR','IN_BOX','OFF_CENTER','OUTSIDE_LATERAL','TOO_NEAR'].includes(state.zone)) {
      return this._safe('invalid TargetState');
    }
    if (state.zone!=='TOO_NEAR' && this.mode!=='REVERSE' && this.appliedV>=-c.stopped_speed_mps) {
      this.clearTime+=dt;
      if (this.clearTime>=c.budget_reset_s) {
        this.reverseDistance=0; this.reverseTime=0; this.budgetExhausted=false;
      }
    } else this.clearTime=0;

    // range_error is zero inside the band. Signed bottom offset preserves exit hysteresis.
    const bottomOffset=state.p_smoothed && state.box ?
      state.p_smoothed[1]-state.box[3] : state.range_error_px;
    const enter=state.zone==='TOO_NEAR' && state.range_error_px>c.reverse_enter_px &&
      c.reverse_enabled && !this.budgetExhausted && this.rear.ok;
    if (!enter) { this.confirm=0; this.nearStarted=null; }
    else {
      if (this.nearStarted===null) this.nearStarted=this.time;
      if (fresh) this.confirm=this.time-this.nearStarted;
    }
    if (this.mode==='SAFE_STOP') this.mode=this.mustDwell?'HOLD':'FOLLOW';
    if (this.mode==='REVERSE') {
      if (!c.reverse_enabled) this._hold('reverse disabled');
      else if (this.budgetExhausted) this._hold('reverse budget exhausted');
      else if (!this.rear.ok) this._hold(this.rear.reason);
      else if (bottomOffset<=c.reverse_exit_px) this._hold('reverse exit margin reached');
    } else if (state.zone==='TOO_NEAR') {
      if (!c.reverse_enabled) this._hold('reverse disabled');
      else if (this.budgetExhausted) this._hold('reverse budget exhausted');
      else if (!this.rear.ok) this._hold(this.rear.reason);
      else if (enter && this.confirm>=c.reverse_confirm_s) {
        this.mode='REVERSE'; this.reason='confirmed close target';
      } else this._hold('confirming reverse entry');
    }
    if (this.mode==='HOLD') {
      this.holdTime=Math.abs(this.appliedV)<=c.stopped_speed_mps ? this.holdTime+dt : 0;
      if (state.zone!=='TOO_NEAR' && this.holdTime>=c.direction_change_dwell_s) {
        this.mustDwell=false; this.mode='FOLLOW';
      }
    }

    let desiredV=0;
    if (this.mode==='REVERSE') {
      desiredV=-clamp(Number.isFinite(state.distance_m) ?
        c.k_r*(c.d_near-state.distance_m) : c.v_rev_clipped,
      c.v_rev_min,c.v_rev_max);
      this.reason=Number.isFinite(state.distance_m)?'reverse range correction':'reverse clipped fallback';
    } else if (this.mode==='FOLLOW') {
      this.reason=state.zone==='IN_BOX'?'inside stop band':'rotate only';
      if (state.zone==='FAR') {
        const base=Number.isFinite(state.distance_m) ?
          clamp(c.k_v*(state.distance_m-c.d_far),c.v_min_move,c.v_fwd_max) : c.v_far_fallback;
        const headingFactor=clamp(1-Math.abs(state.heading_error_deg)/c.heading_slow_deg,0,1);
        const gap=(state.p_smoothed && state.box ?
          state.box[1]-state.p_smoothed[1] : -state.range_error_px)+c.far_stop_inset_px;
        const ramp=clamp(gap/c.far_ramp_px,0,1);
        const clip=state.flags?.left_clipped || state.flags?.right_clipped ? c.side_clip_factor : 1;
        desiredV=base*headingFactor*ramp*ramp*(3-2*ramp)*clip;
        this.reason='far target: range × heading × edge ramp × clip';
        if (Math.abs(state.heading_error_deg)>c.turn_in_place_deg) {
          desiredV=0; this.reason='heading exceeds turn-in-place threshold';
        } else if (c.far_stop_inset_px>0 && state.range_error_px===0 &&
                   desiredV<=c.stopped_speed_mps) {
          desiredV=0; this.reason='experimental ramp settled inside band';
        }
      }
    }
    const degrees=Math.sign(state.heading_error_deg)*
      Math.max(0,Math.abs(state.heading_error_deg)-c.heading_deadband_deg);
    let desiredW=clamp(-c.k_w*degrees*Math.PI/180,-c.w_max,c.w_max);
    if (desiredV<0 || this.appliedV < -c.stopped_speed_mps) desiredW*=c.reverse_turn_scale;

    // Brake to zero before a sign reversal, then accelerate in the new direction.
    let target=desiredV;
    if (this.v*target<0) target=0;
    const braking=Math.abs(target)<Math.abs(this.v);
    const acceleration=braking ? c.a_brake : target<0 ? c.a_rev : c.a_fwd;
    this.v=clamp(approach(this.v,target,acceleration*dt),-c.v_rev_max,c.v_fwd_max);
    this.w=clamp(approach(this.w,desiredW,c.alpha_max*dt),-c.w_max,c.w_max);
    this.appliedV=this.v;
    return this._result(desiredV,desiredW,bottomOffset);
  }
}

/** Optional unicycle actuator dynamics, separate from the desired command. */
export class ActuatorModel {
  constructor(config) { this.config=config; this.reset(); }
  reset() { this.time=0; this.queue=[]; this.target={v:0,w:0}; this.actual={v:0,w:0}; }
  update(command,dt,safeStop=false) {
    if (safeStop) { this.reset(); return {...this.actual}; }
    this.time+=dt;
    if (command.debug?.state==='HOLD') {
      // Delayed reverse commands must not be replayed after a stop decision.
      this.queue=[];
      const brakingV=this.actual.v*command.v>0 ?
        Math.sign(this.actual.v)*Math.min(Math.abs(this.actual.v),Math.abs(command.v)) : 0;
      this.target={v:brakingV,w:command.w};
    } else {
      this.queue.push({due:this.time+this.config.command_delay_s,v:command.v,w:command.w});
      while (this.queue.length && this.queue[0].due<=this.time) {
        const {v,w}=this.queue.shift(); this.target={v,w};
      }
    }
    const factor=this.config.actuator_lag_s>0 ? 1-Math.exp(-dt/this.config.actuator_lag_s) : 1;
    this.actual.v+=(this.target.v-this.actual.v)*factor;
    this.actual.w+=(this.target.w-this.actual.w)*factor;
    this.actual.v=clamp(this.actual.v,-this.config.v_rev_max,this.config.v_fwd_max);
    this.actual.w=clamp(this.actual.w,-this.config.w_max,this.config.w_max);
    return {...this.actual};
  }
}
