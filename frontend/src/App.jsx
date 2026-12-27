import { useEffect, useRef, useState } from "react";
import { Bar, Line } from "react-chartjs-2";
import {
  Chart, BarElement, CategoryScale, Legend, LinearScale, LineElement, PointElement, Tooltip,
} from "chart.js";
import DiskView from "./DiskView.jsx";
import LiveMode from "./LiveMode.jsx";

Chart.register(BarElement, CategoryScale, Legend, LinearScale, LineElement, PointElement, Tooltip);

const API = (import.meta.env.VITE_API_URL || "").replace(/\/$/, "");
const WS = API ? API.replace(/^http/, "ws") : `${location.protocol === "https:" ? "wss" : "ws"}://${location.host}`;
const BLUE = "#2563eb";
const ORANGE = "#ea580c";

const DEFAULTS = {
  disk: 200, head: 53, dir: "up", seek: 0.1, return_factor: 1,
  wm: 0.5, wa: 0.3, wx: 0.2, workload: "uniform", count: 30, gap: 0, seed: 1,
  source: "manual", manual: "98, 183, 37, 122, 14, 124, 65, 67",
};

function toPayload(f) {
  const { source, manual, ...cfg } = f;
  for (const k of ["disk", "head", "seek", "return_factor", "wm", "wa", "wx", "count", "gap", "seed"]) {
    if (String(cfg[k]).trim() === "") throw new Error(`${k} is empty`);
    cfg[k] = Number(cfg[k]);
  }
  if (source === "manual") {
    cfg.requests = manual.split(",").map((s) => s.trim()).filter(Boolean).map((s) => {
      const [c, a = "0"] = s.split("@");
      if (c.trim() === "" || Number.isNaN(Number(c)) || Number.isNaN(Number(a)))
        throw new Error(`Bad request "${s}". Use 98 or 98@5`);
      return { cylinder: Number(c), arrival_ms: Number(a) };
    });
    if (!cfg.requests.length) throw new Error("Enter at least one request");
  }
  return cfg;
}

async function post(path, body) {
  const res = await fetch(API + path, {
    method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body),
  });
  if (!res.ok) {
    const e = await res.json().catch(() => ({}));
    const d = e.detail;
    throw new Error(Array.isArray(d) ? d.map((x) => `${x.loc.at(-1)}: ${x.msg}`).join("; ") : d || `Server error ${res.status}`);
  }
  return res;
}

// What one disk shows at a given replay step.
function replayView(r, step) {
  const path = r.head_path;
  const i = Math.max(0, Math.min(step, path.length - 1));
  const tracks = new Map();
  r.order.forEach((s, k) => tracks.set(s.cylinder, (tracks.get(s.cylinder) ?? true) && k < i));
  const first = path.findIndex((v) => v !== path[0]);
  const forward = first < 0 ? 0 : Math.sign(path[first] - path[0]);
  const sign = i ? Math.sign(path[i] - path[i - 1]) : 0;
  return {
    head: path[i],
    tracks: [...tracks].map(([cylinder, served]) => ({ cylinder, served })),
    note: i ? `(${path[i - 1]} → ${path[i]})` : "(start)",
    jump: r.algorithm === "C-LOOK" && sign !== 0 && sign !== forward,
  };
}

export default function App() {
  const [form, setForm] = useState(DEFAULTS);
  const [result, setResult] = useState(null);
  const [steps, setSteps] = useState([]);
  const [history, setHistory] = useState([]);
  const [error, setError] = useState("");
  const [busy, setBusy] = useState(false);
  const socket = useRef(null);

  const loadHistory = () =>
    fetch(API + "/api/history").then((r) => (r.ok ? r.json() : [])).then(setHistory).catch(() => {});

  useEffect(() => { loadHistory(); return () => socket.current?.close(); }, []);

  const field = (key, label, props = {}) => (
    <label>{label}
      <input type="number" value={form[key]} onChange={(e) => setForm({ ...form, [key]: e.target.value })} {...props} />
    </label>
  );
  const select = (key, label, options) => (
    <label>{label}
      <select value={form[key]} onChange={(e) => setForm({ ...form, [key]: e.target.value })}>
        {options.map((o) => <option key={o}>{o}</option>)}
      </select>
    </label>
  );

  function replay(payload) {
    socket.current?.close();
    setSteps([]);
    const ws = new WebSocket(WS + "/ws/live");
    socket.current = ws;
    ws.onopen = () => ws.send(JSON.stringify(payload));
    ws.onmessage = (e) => {
      const m = JSON.parse(e.data);
      if (m.type === "step") setSteps((s) => [...s, m]);
      if (m.type === "error") setError(m.message);
    };
    ws.onerror = () => setError("Live replay could not connect");
  }

  async function run() {
    setError("");
    setBusy(true);
    try {
      const payload = toPayload(form);
      const data = await (await post("/api/run", payload)).json();
      setSteps([]);
      setResult({ ...data, disk: payload.disk, payload });
      replay(payload);
      loadHistory();
    } catch (e) {
      setError(e.message);
    } finally {
      setBusy(false);
    }
  }

  async function download() {
    setError("");
    try {
      const blob = await (await post("/api/report.csv", toPayload(form))).blob();
      const a = document.createElement("a");
      a.href = URL.createObjectURL(blob);
      a.download = "livedisk_report.csv";
      a.click();
      URL.revokeObjectURL(a.href);
    } catch (e) {
      setError(e.message);
    }
  }

  const [look, clook] = result?.results ?? [];
  const metrics = [
    ["total_movement", "Head movement (cylinders)"],
    ["avg_seek_ms", "Average seek time (ms)"],
    ["avg_wait_ms", "Average wait (ms)"],
    ["max_wait_ms", "Maximum wait (ms)"],
  ];
  const fmt = (v) => (Number.isInteger(v) ? v : v.toFixed(2));

  return (
    <main>
      <h1>LiveDisk</h1>
      <p className="sub">Workload-aware LOOK / C-LOOK disk scheduling</p>

      <section className="grid">
        {field("disk", "Disk size")}
        {field("head", "Head position")}
        {select("dir", "Direction", ["up", "down"])}
        {field("seek", "ms per cylinder", { step: 0.01 })}
        {field("return_factor", "C-LOOK return factor", { step: 0.1 })}
        {field("wm", "Weight: movement", { step: 0.1 })}
        {field("wa", "Weight: avg wait", { step: 0.1 })}
        {field("wx", "Weight: max wait", { step: 0.1 })}
        {select("source", "Requests from", ["manual", "generated"])}
        {form.source === "generated" && <>
          {select("workload", "Workload", ["uniform", "clustered", "bimodal", "sequential", "low", "high"])}
          {field("count", "Request count")}
          {field("gap", "Mean arrival gap (ms)")}
          {field("seed", "Seed")}
        </>}
      </section>
      {form.source === "manual" && (
        <label>Request queue (cylinder, or cylinder@arrival_ms)
          <input value={form.manual} onChange={(e) => setForm({ ...form, manual: e.target.value })} />
        </label>
      )}
      <div className="buttons">
        <button onClick={run} disabled={busy}>{busy ? "Running…" : "Run scheduler"}</button>
        <button className="secondary" onClick={download}>Download CSV</button>
      </div>
      {error && <p className="error">{error}</p>}

      <LiveMode getConfig={() => toPayload({ ...form, source: "generated" })} post={post} colors={[BLUE, ORANGE]} />

      {result && <>
        <section className="card">
          <h2>Selected: {result.selected}</h2>
          <p>{result.reason}</p>
          <p className="sub">
            Workload: {result.profile.count} requests, {result.profile.label},{" "}
            {Math.round(result.profile.fraction_above_head * 100)}% at or above the head
          </p>
        </section>

        <section className="card">
          <h2>Head movement on the disk</h2>
          <p className="sub">
            Outer edge = cylinder 0, centre = {result.disk - 1}. Dashed ring = not served yet, solid ring = served.
          </p>
          <div className="disks">
            {[look, clook].map((r, k) => (
              <DiskView key={r.algorithm} title={r.algorithm} color={k ? ORANGE : BLUE} disk={result.disk} speed={500}
                {...replayView(r, steps.length - 1)} />
            ))}
          </div>
          <button onClick={() => replay(result.payload)}>Replay</button>
        </section>

        <section className="card">
          <h2>Live head movement</h2>
          <Line
            data={{
              labels: steps.map((s) => s.i),
              datasets: [
                { label: "LOOK", data: steps.map((s) => s.look ?? null), borderColor: BLUE, backgroundColor: BLUE },
                { label: "C-LOOK", data: steps.map((s) => s.clook ?? null), borderColor: ORANGE, backgroundColor: ORANGE, borderDash: [6, 4] },
              ],
            }}
            options={{
              animation: false,
              scales: {
                x: { title: { display: true, text: "Service step" } },
                y: { min: 0, max: Math.max(...look.head_path, ...clook.head_path) + 5, title: { display: true, text: "Cylinder" } },
              },
            }}
          />
        </section>

        <section className="card">
          <h2>Comparison</h2>
          <table>
            <thead><tr><th>Metric</th><th>LOOK</th><th>C-LOOK</th></tr></thead>
            <tbody>
              {metrics.map(([k, label]) => (
                <tr key={k}><td>{label}</td><td>{fmt(look.metrics[k])}</td><td>{fmt(clook.metrics[k])}</td></tr>
              ))}
              <tr><td>Weighted score (lower is better)</td><td>{look.score.toFixed(3)}</td><td>{clook.score.toFixed(3)}</td></tr>
            </tbody>
          </table>
          <Bar options={{ animation: false, scales: { y: { beginAtZero: true } } }} data={{
            labels: ["Average wait (ms)", "Maximum wait (ms)"],
            datasets: [look, clook].map((r, i) => ({
              label: r.algorithm, data: [r.metrics.avg_wait_ms, r.metrics.max_wait_ms], backgroundColor: i ? ORANGE : BLUE,
            })),
          }} />
          {[look, clook].map((r) => (
            <p key={r.algorithm} className="order">
              <b>{r.algorithm} order:</b> {r.order.map((s) => s.cylinder).join(" → ")}
            </p>
          ))}
        </section>
      </>}

      {history.length > 0 && (
        <section className="card">
          <h2>Recent runs</h2>
          <table>
            <thead><tr><th>Time (UTC)</th><th>Workload</th><th>N</th><th>Selected</th><th>LOOK moves</th><th>C-LOOK moves</th></tr></thead>
            <tbody>
              {history.map((h) => (
                <tr key={h.id}>
                  <td>{h.created.slice(0, 19).replace("T", " ")}</td><td>{h.label}</td><td>{h.n}</td>
                  <td>{h.selected}</td><td>{h.look_movement}</td><td>{h.clook_movement}</td>
                </tr>
              ))}
            </tbody>
          </table>
        </section>
      )}
    </main>
  );
}
