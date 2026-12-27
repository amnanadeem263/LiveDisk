import { useEffect, useRef, useState } from "react";
import DiskView from "./DiskView.jsx";
import { stateAt } from "./timeline.js";

const LIMIT = 1000;

export default function LiveMode({ getConfig, post, colors }) {
  const [cfg, setCfg] = useState(null);        // settings are fixed when a session starts
  const [requests, setRequests] = useState([]);
  const [results, setResults] = useState(null);
  const [time, setTime] = useState(0);         // simulated milliseconds
  const [running, setRunning] = useState(false);
  const [auto, setAuto] = useState(false);
  const [slow, setSlow] = useState(200);       // real ms for one simulated ms
  const [input, setInput] = useState("120");
  const [error, setError] = useState("");
  const clock = useRef(0);
  const list = useRef([]);
  const version = useRef(0);

  // one simulated clock shared by both disks
  useEffect(() => {
    if (!running) return;
    let last = performance.now();
    const id = setInterval(() => {
      const now = performance.now();
      clock.current += (now - last) / slow;
      last = now;
      setTime(clock.current);
    }, 40);
    return () => clearInterval(id);
  }, [running, slow]);

  async function schedule(config, all) {
    const mine = ++version.current;
    try {
      const res = await post("/api/run?save=false", { ...config, requests: all });
      const data = await res.json();
      if (mine === version.current) setResults(data.results);  // ignore out-of-date replies
    } catch (e) {
      setError(e.message);
    }
  }

  // A new request arrives "now", so nothing that already happened can change.
  function add(cylinder, config = cfg) {
    if (!config) return;
    if (!Number.isInteger(cylinder) || cylinder < 0 || cylinder >= config.disk)
      return setError(`Cylinder must be 0 to ${config.disk - 1}`);
    if (list.current.length >= LIMIT) return setError("Request limit reached. Press Start to begin again.");
    setError("");
    list.current = [...list.current, { cylinder, arrival_ms: Number(clock.current.toFixed(3)) }];
    setRequests(list.current);
    schedule(config, list.current);
  }

  const random = () => add(Math.floor(Math.random() * cfg.disk));

  useEffect(() => {
    if (!auto || !running || !cfg) return;
    const id = setInterval(random, 1200);
    return () => clearInterval(id);
  }, [auto, running, cfg]);

  function start() {
    try {
      const config = getConfig();
      clock.current = 0;
      list.current = [];
      version.current += 1;
      setTime(0); setRequests([]); setResults(null); setError("");
      setCfg(config);
      setRunning(true);
    } catch (e) {
      setError(e.message);
    }
  }

  return (
    <section className="card">
      <h2>Live requests</h2>
      <p className="sub">
        Press Start, then add requests while the heads move. The disk settings above are read when you press Start.
      </p>
      <div className="buttons">
        <button onClick={start}>{cfg ? "Restart" : "Start"}</button>
        {cfg && <button className="secondary" onClick={() => setRunning(!running)}>{running ? "Pause" : "Resume"}</button>}
      </div>
      {cfg && <>
        <form className="buttons" onSubmit={(e) => { e.preventDefault(); add(input.trim() === "" ? NaN : Number(input)); }}>
          <input type="number" aria-label="Cylinder" value={input} onChange={(e) => setInput(e.target.value)} />
          <button>Add request</button>
          <button type="button" className="secondary" onClick={random}>Add random</button>
          <label className="check"><input type="checkbox" checked={auto} onChange={(e) => setAuto(e.target.checked)} /> Auto</label>
          <label className="check">Speed
            <select value={slow} onChange={(e) => setSlow(Number(e.target.value))}>
              <option value={500}>slow</option><option value={200}>normal</option><option value={50}>fast</option>
            </select>
          </label>
        </form>
        <p>Simulated time: <b>{time.toFixed(1)} ms</b> · Requests added: <b>{requests.length}</b></p>
        <div className="disks">
          {["LOOK", "C-LOOK"].map((name, i) => {
            const result = results?.[i] ?? { algorithm: name, order: [] };
            const s = stateAt(result, cfg, time);
            const served = new Set(s.done.map((d) => d.id));
            const tracks = new Map();  // solid only when every request on that track is served
            requests.forEach((r, k) => tracks.set(r.cylinder, (tracks.get(r.cylinder) ?? true) && served.has(k + 1)));
            const waiting = requests.filter((_, k) => !served.has(k + 1)).map((r) => r.cylinder);
            return (
              <div key={name}>
                <DiskView title={name} color={colors[i]} disk={cfg.disk} head={s.head} jump={s.jump}
                  tracks={[...tracks].map(([cylinder, served]) => ({ cylinder, served }))}
                  note={s.target === null ? "(idle)" : `→ ${s.target}`} />
                <p className="order">
                  Served {s.done.length} · Moved {s.movement} · Avg wait {s.avgWait.toFixed(2)} ms · Max {s.maxWait.toFixed(2)} ms
                </p>
                <p className="order">Waiting: {waiting.join(", ") || "none"}</p>
              </div>
            );
          })}
        </div>
      </>}
      {error && <p className="error">{error}</p>}
    </section>
  );
}
