# LiveDisk: Workload-Aware Adaptive Disk Scheduling (LOOK / C-LOOK)

C++17 scheduling engine + FastAPI backend + React dashboard.

## Folder map
| Path | What it does |
|---|---|
| `engine/src/scheduler.cpp` | LOOK and C-LOOK simulation and metrics |
| `engine/src/adaptive.cpp` | Scores both and selects one |
| `engine/src/workload.cpp` | Workload generation and analysis |
| `engine/src/main.cpp` | Command line, JSON output, CSV reports |
| `engine/tests/` | Automated tests |
| `backend/main.py` | REST API, WebSocket, run history |
| `frontend/src/App.jsx` | Dashboard and charts |

## Step 1: Create the repository
1. Sign in at github.com (create a free account if needed).
2. New repository, name it `LiveDisk`, tick **Add a README**, Create.

## Step 2: Open Codespaces
1. On the repository page: **Code > Codespaces > Create codespace on main**.
2. Drag `LiveDisk.zip` into the file list on the left.
3. In the terminal:

       unzip -o LiveDisk.zip && rm LiveDisk.zip

## Step 3: Build and test

    bash setup.sh

You should see `All tests passed`.

## Step 4: Try the C++ program

    cd engine
    ./livedisk run --requests 98,183,37,122,14,124,65,67 --head 53 --disk 200
    ./livedisk run --workload clustered --count 40 --gap 5 --seed 3
    ./livedisk run --workload uniform --csv order.csv
    make bench          # all scenarios, writes reports/summary.csv and reports/runs.csv
    cd ..

Expected for the first command: LOOK moves 299 cylinders, C-LOOK 322.

## Step 5: Run the web app

    bash start.sh

Open the **Ports** tab and open port **5173**. Ctrl+C stops the app.

## Step 6: Save your work

    git add .
    git commit -m "LiveDisk: first working version"
    git push

## Step 7 (optional): PostgreSQL with Neon
Without this, history is stored in a local SQLite file.
1. Create a free project at neon.com and copy the connection string.
2. In the Codespaces terminal: `export DATABASE_URL='paste-it-here'`, then `bash start.sh`.

Never write the connection string into a file that you commit.

## Step 8 (optional): Put it online
**Backend on Render**
1. New > Web Service > connect the `LiveDisk` repository.
2. Language **Docker**, Dockerfile path `backend/Dockerfile`, Docker build context `.`, instance type Free.
3. Environment variable `DATABASE_URL` = your Neon string.
4. Deploy. Open `https://<your-service>.onrender.com/api/health`; it should show `"ok": true`.

**Frontend on Vercel**
1. Add New > Project > import the repository.
2. Root Directory `frontend` (Vercel detects Vite).
3. Environment variable `VITE_API_URL` = your Render URL, then Deploy.
4. Back in Render add `ALLOWED_ORIGINS` = your Vercel URL (no trailing slash).

Free Render services sleep when idle, so the first request can take about a minute.
Without Neon, history on Render is lost whenever the service restarts.

## Live requests
In the dashboard, press **Start** in the Live requests box and add requests while the heads move
(or tick **Auto**). Each request is stamped with the current simulated time, and the C++ engine
recalculates the schedule. A seek already in progress is finished first. These are simulated
requests, not requests from a real disk. Both disks share one simulated clock.

## How it works
- A request is served only after it has arrived.
- LOOK reverses when nothing is left ahead. C-LOOK jumps to the far end and keeps its direction.
- Total head movement includes the C-LOOK return jump.
- Waiting time = time the head reaches the request - arrival time.
- Average seek time = total seek time / number of requests.
- `return factor` scales the time (not the distance) of the return jump. 1 means a normal seek;
  0.3 is an assumption that a long return stroke is much cheaper.
- The disk animation shows both heads step by step (one service per step), not on a shared clock.
- Score = weighted mean of movement, average wait and maximum wait, each divided by the larger
  of the two algorithms' values. Lower wins; ties go to LOOK.

## An important result for your report
If every request is already queued at time 0 and the return factor is 1, **C-LOOK can never
beat LOOK** (same starting direction). Both serve the requests ahead of the head identically.
For those behind, LOOK takes them on the way back, while C-LOOK first travels to the far end
and then comes forward, so none is reached sooner and total movement is never lower.

So an adaptive choice only matters when requests keep arriving (`--gap` above 0) or the return
stroke is cheaper (`--return-factor` below 1). `make bench` measures both.

## Limitation
The selector replays the whole workload with both algorithms and then picks one. This compares
them fairly, but a real disk cannot know future arrivals. A predictive selector that decides from
the current queue only would be the natural future work.
