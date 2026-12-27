// Where is the head at simulated time t?  Uses the schedule returned by the C++ engine.
export function stateAt(result, cfg, t) {
  const up = cfg.dir === "up";
  let head = cfg.head, movement = 0, jump = false, target = null;
  const done = [];
  for (const s of result.order) {
    const isJump = result.algorithm === "C-LOOK" && s.seek > 0 && (s.cylinder > head) !== up;
    const duration = s.seek * cfg.seek * (isJump ? cfg.return_factor : 1);
    if (s.served_ms <= t) {
      done.push(s);
      movement += s.seek;
      head = s.cylinder;
      continue;
    }
    const start = s.served_ms - duration;
    if (t > start && duration > 0) {  // the head is between two cylinders
      const part = (t - start) / duration;
      movement += s.seek * part;
      head += (s.cylinder - head) * part;
      jump = isJump;
      target = s.cylinder;
    }
    break;
  }
  const waits = done.map((s) => s.waiting_ms);
  return {
    head, jump, target, done, movement: Math.round(movement),
    avgWait: waits.length ? waits.reduce((a, b) => a + b, 0) / waits.length : 0,
    maxWait: waits.length ? Math.max(...waits) : 0,
  };
}
