"""LiveDisk API. All scheduling is done by the C++ engine; this file only calls it."""
import asyncio
import csv
import io
import json
import os
import sqlite3
import subprocess
from contextlib import closing
from datetime import datetime, timezone
from pathlib import Path
from typing import List, Literal, Optional

from fastapi import FastAPI, HTTPException, WebSocket, WebSocketDisconnect
from fastapi.middleware.cors import CORSMiddleware
from fastapi.responses import Response
from pydantic import BaseModel, Field, ValidationError

ROOT = Path(__file__).resolve().parent.parent
ENGINE = os.getenv("ENGINE_PATH", str(ROOT / "engine" / "livedisk"))
DATABASE_URL = os.getenv("DATABASE_URL")  # Neon PostgreSQL; SQLite is used if not set
SQLITE_PATH = str(Path(__file__).with_name("history.db"))
ORIGINS = os.getenv("ALLOWED_ORIGINS", "*").split(",")

app = FastAPI(title="LiveDisk")
app.add_middleware(CORSMiddleware, allow_origins=ORIGINS, allow_methods=["*"], allow_headers=["*"])


class Item(BaseModel):
    cylinder: int = Field(ge=0, le=999_999)
    arrival_ms: float = Field(0, ge=0, le=1e9)


class RunConfig(BaseModel):
    disk: int = Field(200, ge=2, le=1_000_000)
    head: int = Field(53, ge=0)
    dir: Literal["up", "down"] = "up"
    seek: float = Field(0.1, gt=0, le=1000)
    return_factor: float = Field(1.0, ge=0, le=10)
    wm: float = Field(0.5, ge=0, le=100)
    wa: float = Field(0.3, ge=0, le=100)
    wx: float = Field(0.2, ge=0, le=100)
    requests: Optional[List[Item]] = Field(None, max_length=1000)
    workload: Literal["uniform", "clustered", "bimodal", "sequential", "low", "high"] = "uniform"
    count: int = Field(40, ge=1, le=1000)
    gap: float = Field(0, ge=0, le=1e6)
    seed: int = Field(1, ge=0, le=2_000_000_000)


def run_engine(cfg: RunConfig) -> dict:
    args = [ENGINE, "run", "--json", "--disk", str(cfg.disk), "--head", str(cfg.head), "--dir", cfg.dir,
            "--seek", str(cfg.seek), "--return-factor", str(cfg.return_factor),
            "--wm", str(cfg.wm), "--wa", str(cfg.wa), "--wx", str(cfg.wx)]
    if cfg.requests:
        args += ["--requests", ",".join(f"{r.cylinder}@{r.arrival_ms}" for r in cfg.requests)]
    else:
        args += ["--workload", cfg.workload, "--count", str(cfg.count), "--gap", str(cfg.gap),
                 "--seed", str(cfg.seed)]
    try:
        proc = subprocess.run(args, capture_output=True, text=True, timeout=20)
    except FileNotFoundError:
        raise HTTPException(500, "Engine not built. Run: make -C engine")
    except subprocess.TimeoutExpired:
        raise HTTPException(500, "Engine timed out")
    if proc.returncode != 0:
        raise HTTPException(400, proc.stderr.strip() or "engine failed")
    return json.loads(proc.stdout)


# ---------- history ----------
def connect():
    if DATABASE_URL:
        import psycopg
        return psycopg.connect(DATABASE_URL), "%s", "SERIAL PRIMARY KEY"
    return sqlite3.connect(SQLITE_PATH), "?", "INTEGER PRIMARY KEY AUTOINCREMENT"


def save_run(cfg: RunConfig, out: dict) -> None:
    conn, p, key = connect()
    look, clook = (r["metrics"] for r in out["results"])
    row = (datetime.now(timezone.utc).isoformat(timespec="seconds"), out["profile"]["label"],
           out["profile"]["count"], out["selected"], look["total_movement"], clook["total_movement"],
           look["avg_wait_ms"], clook["avg_wait_ms"], cfg.model_dump_json())
    with closing(conn):
        conn.execute(f"CREATE TABLE IF NOT EXISTS runs (id {key}, created TEXT, label TEXT, n INTEGER, "
                     "selected TEXT, look_movement BIGINT, clook_movement BIGINT, "
                     "look_wait DOUBLE PRECISION, clook_wait DOUBLE PRECISION, config TEXT)")
        conn.execute("INSERT INTO runs (created, label, n, selected, look_movement, clook_movement, "
                     f"look_wait, clook_wait, config) VALUES ({','.join([p] * 9)})", row)
        conn.commit()


def read_history() -> list:
    conn, _, _ = connect()
    cols = ["id", "created", "label", "n", "selected", "look_movement", "clook_movement", "look_wait", "clook_wait"]
    with closing(conn):
        try:
            rows = conn.execute(f"SELECT {', '.join(cols)} FROM runs ORDER BY id DESC LIMIT 20").fetchall()
        except Exception:  # table does not exist yet
            return []
    return [dict(zip(cols, r)) for r in rows]


# ---------- routes ----------
@app.get("/api/health")
def health():
    return {"ok": True, "engine": Path(ENGINE).exists(), "database": "postgres" if DATABASE_URL else "sqlite"}


@app.post("/api/run")
def run(cfg: RunConfig, save: bool = True):
    out = run_engine(cfg)
    if not save:  # live mode calls this once per new request
        return out
    try:
        save_run(cfg, out)
        out["saved"] = True
    except Exception as exc:  # a database problem should not hide the result
        print("history not saved:", type(exc).__name__)
        out["saved"] = False
    return out


@app.get("/api/history")
def history():
    try:
        return read_history()
    except Exception:
        raise HTTPException(503, "database unavailable")


@app.post("/api/report.csv")
def report(cfg: RunConfig):
    out = run_engine(cfg)
    buf = io.StringIO()
    w = csv.writer(buf)
    w.writerow(["algorithm", "total_movement", "avg_seek_ms", "avg_wait_ms", "max_wait_ms", "selected"])
    for r in out["results"]:
        m = r["metrics"]
        w.writerow([r["algorithm"], m["total_movement"], m["avg_seek_ms"], m["avg_wait_ms"], m["max_wait_ms"],
                    r["algorithm"] == out["selected"]])
    w.writerow([])
    w.writerow(["algorithm", "step", "request_id", "cylinder", "arrival_ms", "served_ms", "waiting_ms", "seek"])
    for r in out["results"]:
        for i, s in enumerate(r["order"], 1):
            w.writerow([r["algorithm"], i, s["id"], s["cylinder"], s["arrival_ms"], s["served_ms"],
                        s["waiting_ms"], s["seek"]])
    return Response(buf.getvalue(), media_type="text/csv",
                    headers={"Content-Disposition": "attachment; filename=livedisk_report.csv"})


@app.websocket("/ws/live")
async def live(ws: WebSocket):
    """Client sends a RunConfig; server replays the head movement one stop at a time."""
    await ws.accept()
    try:
        cfg = RunConfig.model_validate_json(await ws.receive_text())
        out = await asyncio.to_thread(run_engine, cfg)
        paths = [r["head_path"] for r in out["results"]]
        steps = max(len(p) for p in paths)
        delay = min(0.7, 20 / steps)  # a full replay takes at most about 20 s
        for i in range(steps):
            await ws.send_json({"type": "step", "i": i, "look": paths[0][i], "clook": paths[1][i]})
            await asyncio.sleep(delay)
        await ws.send_json({"type": "done"})
        await ws.close()
    except (ValidationError, HTTPException) as exc:
        await ws.send_json({"type": "error", "message": str(getattr(exc, "detail", exc))})
        await ws.close()
    except WebSocketDisconnect:
        pass
