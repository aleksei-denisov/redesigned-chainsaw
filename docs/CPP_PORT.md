# C++ / Qt Quick port (branch `cpp-core`)

Goal: one application written in **C++ with a Qt Quick (QML) interface** that has the full
feature set of both current versions — the desktop app (`pendulum_sim/ui`, Qt Widgets) and the
Qt Quick app (`pendulum_sim/quick`) — on Android, iOS/iPadOS, macOS, Windows and Linux.

The Python package is not changed by the port. It stays the **reference implementation**: Phase 1
adds scripts in `cpp/reference/` that run it and write golden data, and every C++ module must
reproduce those results within a stated tolerance.

## Decisions

| Question | Decision |
|---|---|
| Desktop interface | Same QML as mobile, with a wide (desktop) layout. Qt Widgets is not kept. |
| Default core behaviour | `quick-core-v2` (push at the tapped point, push force, auto-tune with Ki ≠ 0, gain limits, selected loops) on every platform. The classic behaviour stays available as a setting (`pendulum::CoreMode`). |
| iOS | Only after the Android build passes its tests on the Xiaomi Mi Pad 6. |
| Intermediate Python bindings (pybind11) | No — the core is rewritten in C++ directly. |
| Feature scope | The **union** of all versions: anything that exists in the desktop app, the first Android app (`pendulum_sim/mobile`) or the Qt Quick app is implemented in the C++ app. |
| Graph analyser | Modelled on the first Android app's explorer (`mobile/plot_view.py`), available on phone, tablet and desktop — see below. |

## Improvements over the Python version

Found while porting; the C++ version fixes or adds these (the Python versions stay as they are).

| # | Finding | C++ version |
|---|---|---|
| 1 | Auto-tune "All loops (LQR design)" can return a controller weaker than the current one: the current controller is measured but is not a candidate (seen: 4.48 N result vs 5.12 N before, `single_cart_full`, quick preset) | The current controller is always a candidate, so the result is never worse than before tuning |
| 2 | Saturated, near bang-bang control (e.g. `double_fixed_lqr`: Kp up to −647 against 2 N·m) makes runs extremely sensitive to rounding: a switch moves by one controller sample | Saturation indicator: share of time at the actuator limit, with a warning when it is high; graphs mark saturated stretches |
| 3 | Sensor noise and auto-tune sampling use NumPy's generator; results differ between Python and C++ | One seedable generator in the core, the same on every platform, so a seed reproduces a run on desktop, phone and tablet alike |
| 4 | Auto-tune runs in processes (Android: limited) | Thread pool on every platform, including iOS |
| 5 | LQR gains are designed in continuous time. At the 500 Hz controller rate with the actuator lag the tuned gains of `double_cart_lqr`, `double_fixed_lqr` and `triple_cart_lqr` are unstable as a sampled loop: the command flips between the limits at every sample (about 250 flips a second, the actuator at its limit 90–100 % of the time) | Seeding designs the gains for the sampled loop and the actuator lag (`robustLqrGain`): the effort weight is raised until the loop tolerates 1.6 × more gain; a design that is fine stays exactly the continuous LQR. Used by the built-in scenarios, **Seed gains from LQR** and Auto-tune. A warning appears when the command chatters for 2 s |
| 6 | Pushes are horizontal only; the pendulum view cannot be moved or zoomed by touch | Rubber-band **punch** at any angle (force with a vertical component at any point, `Simulator::applyPunch`), and pinch / two-finger pan of the pendulum view |

## Layout

```
cpp/
  CMakeLists.txt        options: PENDULUM_BUILD_TESTS (ON), PENDULUM_BUILD_APP (OFF, needs Qt 6)
  core/                 Qt-free library: physics, control, simulation, session (mirrors pendulum_sim/*)
  tests/                GoogleTest unit + reference-comparison tests
  reference/            Python golden-data generators (Phase 1) and data/
  app/                  Qt Quick application (Phase 5+)
```

The layer rules from `CLAUDE.md` apply unchanged: `core` never includes Qt. Dependencies:
Eigen 3.4 (system package if found, otherwise fetched from its GitHub mirror) and GoogleTest
(tests only). Qt 6.5+ is needed only for `app/`.

```bash
cmake -S cpp -B cpp/build -DCMAKE_BUILD_TYPE=Release
cmake --build cpp/build --parallel
ctest --test-dir cpp/build --output-on-failure
# with the app (Qt 6 installed):
cmake -S cpp -B cpp/build -DPENDULUM_BUILD_APP=ON
./cpp/build/pendulum_bench                 # physics + controller speed
```

CI: `.github/workflows/cpp.yml` (core tests on Linux/macOS/Windows, app build on Linux).
The JSON library is nlohmann/json (config and result files, reference data).

## Status

| Phase | State |
|---|---|
| 0 | Done — skeleton, CI, feature matrix |
| 1 | Done — golden data in `cpp/reference/data`, see [cpp/reference/README.md](../cpp/reference/README.md) |
| 2 | Done — physics and controllers, matching the reference data (physics to 1e-12) |
| 3 | Done — simulation engine, experiments, scenarios, auto-tune (improvements 1–4 included) |
| 4 | Done — session layer: edit rules, Session + operations, undo/redo, slider mappings, forms, texts, background jobs |
| 5 | In progress — stage 1 done: app shell, Simulate, Graphs and Settings screens on the C++ core; Android APK in CI. Stage 2 done: Controller and Model screens. Stage 3 done: Auto-tune and Experiments screens. Stage 4 done: graph analyser (device check pending) |
| 6 | In progress — stage 1 done: configuration and experiment files, menu, keyboard shortcuts, About; stage 2 done: native macOS menu bar (not yet run on a Mac), recent files, "Save changes?" on exit (below); the "?" rows of the feature matrix are checked |

### Phase 5, stage 1: the app on the C++ core

`cpp/app` is the Qt Quick app with the C++ backend. The QML is **shared** with the Python
Qt Quick app: `pendulum_sim/quick/qml` and the fonts are compiled into the app's resources
unchanged, and the C++ objects carry the same names, properties and functions as the Python
bridges.

| C++ (`cpp/app/backend`) | Python original | Notes |
|---|---|---|
| `simhost` | `quick/backend/sim_source.py` | Physics on its own thread (2 ms tick, `RealtimeStepper`); state samples interpolated per frame; telemetry ring; commands = session operations |
| `simulation` | `simulation.py` | `sim` |
| `settings` | `settings.py`, `shell.py` | `Settings`, `App`, `scenarios`; same QSettings keys |
| `frames` | `frames.py`, `pacing.py` | `frames`: vsync loop, auto pacing (120/60/40/30), paced frames from the swap |
| `graphmath`, `graphs` (+ `GraphWorker` thread), `lineitem` | `signals.py`, `scale.py`, `linegeom.py`, `curves.py`, `graphs.py`, `lineitem.py`, `mobile/plot_math.py` | `graphs`, `GraphLines`; computed on a background thread (the GUI thread only snapshots the views and swaps in finished triangles; latest request wins); the whole window is recomputed per refresh, columns fixed in time; new graphable signal `saturated` |
| `panel` | `panel_model.py`, `panel.py`, `trail.py`, `trailgeom.py` | `panel` (tiles, layouts, values, status), `trail` |
| `benchmark` | `bench.py` | `bench`: four phases (Simulate 1×, pushes, 4×, Graphs), `--benchmark` prints the report |

Every screen of the Qt Quick app now runs on the C++ core (no placeholders left).

### Phase 5, stage 2: Controller and Model screens

| C++ (`cpp/app/backend`) | Python original | Notes |
|---|---|---|
| `formmodel` | `formmodel.py` | A core form as a QML list model: section and field rows, folding, sub-pages, partial rebuilds that keep the scroll position, slider position / value / − + through the core's `sliders` |
| `parameters` | `parameters.py` | `model` (plant + simulation settings) and `controller` (loops, LQR weights, seeding, restore gains, reset integrators, live outputs at 5 Hz); undo / redo / reset with the core's `EditHistory`; `applyTuning` and `useRunGains` ready for Auto-tune and Experiments |

The backend is now a static library (`pendulum_app_backend`) shared by the app and its tests:
`cpp/app/tests/test_parameters.cpp` (GoogleTest, headless) checks structural edits rebuilding
the loops, undo / redo / reset, simulation settings in ms, LQR seeding and restoring gains, a
new scenario clearing the history, the slider helpers, sub-pages and live outputs. CI runs them
in the app job (`ctest -R ^App`) and adds Controller and Model screenshots.

### Phase 5, stage 3: Auto-tune and Experiments screens

| C++ (`cpp/app/backend`) | Python original | Notes |
|---|---|---|
| `autotune` | `autotune.py` | `autotune`: set-up (presets with time estimates from a one-off device calibration, quick-core-v2 options stored under the same QSettings key), running (progress, best so far, best push per candidate, candidates of the round, 10 Hz), result (headline, notes, gains before / after, response metrics, θ1 before / after); Apply keeps the user's push force; the simulation is paused during the search and resumed after; leaving the app cancels it |
| `experiments` | `experiments.py` | `experiments`: settings form, runs on `ExperimentWorker`, "Same start" from the first run, colour per run, plots thinned to ≤ 600 points (min / max per bucket), show / hide, use gains (undoable), remove, clear |

Better than Python here:

- The search keeps the current controller as a candidate, so a result is never worse than the
  gains before tuning; the notes say "No candidate beat the current gains – they are kept"
  when that happens (improvement 1). The search runs on a thread pool on every platform,
  Android included (improvement 4).
- A run that spends ≥ 10 % of its time at the actuator limit triggers a warning message, and
  each run carries the saturation note (`note` in `runs`) for the screen (improvement 2).

Tests: `cpp/app/tests/test_jobs.cpp` – a short search from set-up through Apply (never worse,
push force kept, simulation paused and resumed, undoable), cancelling a thorough search, the
options map, two experiment runs with plots, "Same start", use gains, hide, remove (colours stay),
clear, and peak-keeping thinning. New command-line options for CI screenshots:
`--autotune running|result` and `--experiments`.

```bash
cmake -S cpp -B cpp/build -DPENDULUM_BUILD_APP=ON && cmake --build cpp/build --parallel
cpp/build/app/PendulumCpp                       # --theme dark --screen graphs --scenario double_cart_lqr
cpp/build/app/PendulumCpp --benchmark           # performance test, report on stdout
cpp/build/app/PendulumCpp --smoke-test 3        # visit the screens and the graph analyser, fail on QML warnings
```

Android: CI builds `PendulumCpp.apk` (application id `com.adenisov.invertedpendulumcpp`, Android 9+,
arm64) and publishes it as the pre-release **android-cpp-latest**; it installs next to both
Python apps for a side-by-side comparison on the device.

First measurement on the Xiaomi Mi Pad 6 (Android 11, 120 Hz, pixel ratio 2.25, triple pendulum):
120 fps in every phase, 3 dropped frames of ~3800; GUI work per frame mean 1.6–2.1 ms, p95 up to
6.9 ms on the Graphs screen, where the graph calculation (p95 5.8 ms) still ran in the frame. It now
runs on its own thread (`GraphWorker`), and the report shows rate changes with their reason.

Second measurement: Graphs screen GUI work p95 6.86 → 3.45 ms, graph work left on the GUI thread
p95 0.24 ms. Phase 1 showed one step down to 60 fps for 3.3 s with 0 % missed frames, caused by a
short work spike (p95 8.8 ms). Two changes followed:

- **Pacer rule (differs from Python):** the rate is lowered only when frames are really late —
  more than the miss fraction, or some misses while work p95 no longer fits the interval. Work
  alone no longer lowers it; the Python pacer did.
- **Dropped-frame count:** each frame is judged against the interval of the rate it was paced at,
  not the rate at the end of the phase.

Third measurement (commit 922488d): **120 fps in all four phases, no rate changes, 1 dropped frame
of 3824.**

| Phase | fps | Dropped | GUI work (mean / p95) | Graphs: background / GUI p95 |
|---|---|---|---|---|
| Simulate 1× | 120.0 | 0 | 2.37 / 4.01 ms | 1.69 / 0.13 ms |
| Simulate, pushes | 119.9 | 1 | 3.31 / 4.91 ms | 2.12 / 0.12 ms |
| Simulate 4× | 119.9 | 0 | 1.98 / 3.55 ms | 2.18 / 0.09 ms |
| Graphs screen, pushes | 119.9 | 0 | 1.38 / 3.21 ms | 5.42 / 1.21 ms |

Physics costs 0.013–0.023 ms CPU per step (about 2.5 % of one core at 1×). Phase 5 performance
work is done; the worst GUI frame uses under 40 % of the 8.3 ms budget.

Performance test, desktop CI-class machine with software rendering (Mesa llvmpipe, 60 Hz):

| Phase | fps | Dropped | GUI work per frame (mean / p95) | Graph refresh p95 |
|---|---|---|---|---|
| Simulate 1× | 62.5 | 0 | 0.51 / 0.89 ms | 0.33 ms |
| Simulate, pushes | 62.5 | 0 | 0.61 / 1.29 ms | 0.90 ms |
| Simulate 4× | 62.5 | 0 | 0.53 / 0.85 ms | 0.53 ms |
| Graphs screen, pushes | 62.5 | 0 | 0.60 / 1.06 ms | 1.14 ms |

### Phase 5, stage 4: graph analyser

Every graph opens full-screen: live graphs (Graphs cards and Simulate graph tiles), experiment
charts, and the Auto-tune progress charts and before / after preview. The behaviour follows the
feature list under "Graph analyser" below; Back and **Close** return to the screen it came from.

| New | Contents |
|---|---|
| `core/session/plot` | Qt-free plot maths ported from `mobile/plot_math.py` (visible slice, min / max downsampling, ranges, zoom, read-out, CSV identical to Python's); golden group `plot.json` |
| `core/session/explorer` | `Explorer`: view window, Live / Scroll / Fit / Now, drag, pinch, tap and double tap, wheel, read-out cursor, second axis for a graph that mixes two units |
| `core/simulation/recording` | `Recording`: every telemetry column of the run, up to 360 000 rows (30 minutes at 200 Hz, about 50 MB) |
| `app/backend/explorer` | `ExplorerBridge` (`explorer` in QML): draws the visible part as scene-graph geometry, shades saturated stretches on live graphs, writes CSV and PNG to a path or a `content://` URI |
| `quick/qml/GraphExplorer.qml` | The screen. Shared QML: it is only loaded when the `explorer` object exists, so the Python Qt Quick app is unchanged |

Behaviour to know:

- The recording starts again on reset or a new configuration. Telemetry faster than 200 Hz keeps
  less than 30 minutes.
- Saturated stretches are shaded on live graphs only; experiment runs show the saturation warning
  on their cards instead.
- A live run shorter than the time window now starts the axis at 0 s (no negative time).
- Each pixel column is drawn as one point through the middle of its min / max, with a translucent
  band for the range (as on the Graphs cards); a min / max zigzag looked beaded and twinkled while the
  view followed the run. Dashes (the push curve) are placed in time, not on the screen, so they no
  longer crawl along the line.
- There is no min / max pyramid: each redraw scans the visible samples. With a full 30-minute
  recording on the development machine, drawing all of it (3 curves) took 6–8 ms and a zoomed
  view under 1 ms. Whether the tablet holds 120 fps fully zoomed out is **not measured yet**; the
  debug overlay shows "graph … ms".

Tests: `cpp/tests/test_explorer.cpp` and `cpp/app/tests/test_explorer_bridge.cpp`. CI adds a
screenshot (`--screenshot … --explorer angle`). Two-finger gestures are unit-tested only, and
saving through Android's file dialog has to be checked on a device. A Linux build against the
distribution's Qt also needs the QML modules for `QtCore` and `QtQuick.Dialogs`.

### Seeding for the sampled loop (improvement 5)

Found on the tablet: near equilibrium the actuator sat at its limit and the command changed direction
every sample. A real actuator cannot do that. The cause is not the physics: a zero-order hold at 500 Hz
plus the 2 ms actuator lag make the high-gain loop unstable at the sample rate; the limit turns the
instability into a constant switching. At 1 kHz the same gains are quiet.

| Scenario | Python / classic gains | Seeded for the sampled loop |
|---|---|---|
| double_fixed_lqr | 479 flips/s, saturated 92 %, mean 0.6 of 2 N·m | no flips, 0 % saturated, max push 0.84 N (same) |
| double_cart_lqr | stable only in continuous time | max push 0.54 N (same) |
| triple_cart_lqr | 337 flips/s, 17 % saturated just after the start | 0.8 flips/s, 0 %, max push 0.122 N (was 0.124) |

- `sampledGainMargin` (`control/lqr`): discretises the plant with the actuator lag and the hold
  (`SeedTiming`, from the controller rate and the actuator time constant) and finds how much more gain
  the loop tolerates. `robustLqrController` raises the effort weight in steps of 1.25 until the margin is
  at least `kRequiredGainMargin` = 1.6.
- `scenario()` returns the robust gains; `classicScenario()` the exact Python gains (parity tests).
- `Simulator::chatterFraction()` (share of controller updates that swing from one limit to the other,
  about 1 s average) and a warning in the app after 2 s above `kChatterWarning` = 0.15, once per episode.
- Python is unchanged and still has the chattering gains.

### Pendulum view: pan, zoom and the rubber-band punch

Gestures on the Simulate screen (`PendulumView.qml`, shared with the Python app):

| Gesture | Effect |
|---|---|
| Tap on the pendulum | Push that point sideways with the push force (as before) |
| One-finger drag, anywhere | Rubber band (the one-finger pull of earlier versions is off in the C++ app; the Python app keeps it): touch-down is the anchor. On release a weight flies from the finger through the anchor (faster for a longer pull, 900–3200 px/s) and punches the first point of the pendulum or the cart it touches (checked in 2 px steps against the links and the cart body), at the moment it gets there, with the push force along its flight for 0.1 s. It stops touching the surface for 70 ms, then bounces off (direction reflected on the surface, a third of the speed, a little gravity) and fades. A cart punch is a punch at ratio 0 of segment 0, the pivot: the cart takes the horizontal part, the rail the rest. One weight at a time, a second finger cancels the band, a miss flies off the screen, a pull under 20 px does nothing. The touch-down point comes from a `PointHandler` (the DragHandler's `centroid.pressPosition` reads (0, 0) for touch on Android) |
| Two fingers | Pinch zooms (0.25–8 ×) around the point between the fingers, moving them moves the view |
| Double tap on empty space, **Fit view** | Back to the fitted view |
| **Follow cart** (button next to Fit view, shown once the view is zoomed or moved) | The view moves sideways along with the cart: when the cart comes closer than 30 % of the width to a side edge, the view moves just enough (35 % of the gap per frame) to bring it back. Paused while you pinch or move the view. Stored as `Settings.followCart` (QSettings `quick/follow_cart`, both apps); the button stays while it is on, also in the fitted view, so it can be switched off |
| Desktop | Wheel zooms at the cursor; right or middle button drag moves the view |

The punch needs `sim.punchAt`, which only the C++ app has; in the Python app a drag still pulls the point
it starts on. A band may start only once per touch-down: when a second finger interrupts it (a pinch), the finger that stays down cannot start another one until all fingers have lifted. A shot leaves only once the finger has lifted (a drag that lost its grab shoots nothing),
and the mouse-only pan handler is limited to mouse devices (touch has no buttons, so it used to pan
with one finger while the band was stretched).

**Push height.** The push sheet (the force button in the dock) also sets where **Left** / **Right**
push: 25 %, 50 %, 75 % of the pendulum's length from the pivot, or the tip. The button reads e.g.
"2.5 N · 50 %". Stored as `Settings.pushHeight` (QSettings `quick/push_height`, both apps). Physics: `PushLoad` carries Σ Fx·a_j and Σ Fy·a_j per angle, giving
Q_j = Fx·a_j·cos θj − Fy·a_j·sin θj (the cart takes Fx only); a horizontal punch is bit-identical to
the old push, and the vertical terms are skipped when there are none, so the Python parity holds.
Tests: `AngledPush.*` (virtual work against a numerical Jacobian, fast path against the reference
equations, a vertical force on an upright link, horizontal punch equals push, downward punch on a
leaning link) and `App.Punch.*`.

### Phase 6, stage 1: files, menu, shortcuts and About

The audit of the "?" rows of the feature matrix found these already working (undo / redo, Left / Right push,
loop and window choice, wrapped angles, calm scaling, Use gains, the live auto-tune chart, exit confirmation,
previous-start recovery). The real gaps were files and the desktop menu, now built:

- **`backend/fileio`**: the core's path-based functions (`loadConfig`, `saveExperiments`, `exportCsv` …) need a local path. A local file is used in place;
  any other address (Android `content://` documents) is staged through a temporary file and copied with `QFile`.
  Errors become messages ("Could not open the configuration: …"); nothing changes when a file is bad.
- **`FilesBridge` (`files`, C++ app only)**: `openConfig`, `saveConfig`, `saveCurrent` (writes the file of the last open / save; another
  scenario forgets it so Save cannot overwrite the wrong file), `ask(what, index)` (buttons, menu and shortcuts ask; `FileDialogs.qml`
  opens the system dialog), `version`, `qtVersion`. The experiment form's settings are saved with the configuration.
- **`ExperimentsBridge`**: `saveRuns`, `loadRuns` (appends, colours and the run counter carry on), `exportCsv(i)`, `suggestedCsvName`.
- **QML** (shared files; everything C++-only sits behind `typeof files !== "undefined"`, so the Python app is unchanged):
  `FileDialogs.qml` and `AppMenu.qml` (loaded by `Shell.qml` only with `files`), buttons on Settings → Scenario (*Open…, Save, Save as…*)
  and on Experiments (*Load runs…, Save runs…*, *Export CSV* per run). The dialogs set `explorer.picking`, so a running auto-tune is not
  cancelled when the system picker sends the app to the background.
- **Menu** (wide layout, **Menu** button in the dock): File (open / save / save as, load / save runs, New from scenario), Simulation, View
  (Fit view, Follow cart), Help (About, Quit). It is an in-app menu, the same on every platform, not a native menu bar. Quit asks "Exit the app?".
- **Shortcuts** (`Shell.qml`, both apps; Ctrl is Cmd on the Mac): Space start / pause, F5 start, F6 pause, Ctrl+R reset, Ctrl+Shift+R restart,
  F7 step, Ctrl+← / Ctrl+→ push, Ctrl+0 fit view, Ctrl+1 … 7 the screens. C++ only (`AppMenu.qml`): Ctrl+O open, Ctrl+S save, Ctrl+Shift+S save as,
  Ctrl+Q quit, F1 About, Esc closes the menu or About.
- The desktop close button asks "Exit the app?" at once, from every screen (`Main.qml`).

Tests: `cpp/app/tests/test_files.cpp` (config round trip with experiment settings, Save to the same file and forgetting it, bad and missing files,
runs save / load / CSV, "nothing to save", "not a runs file", the staged path, display names, `ask`). Not tried on a device: the Android document picker
(`content://` open and save).

### Phase 6, stage 2: native menu bar, recent files, unsaved changes

- **Recent files**: `FilesBridge::recent` (QSettings `quick/recent_configs`, newest first, at most 8, filled by every open and save), `openRecent(url)` (a file that
  cannot be opened any more is dropped from the list), `clearRecent()`. In the in-app menu: File → *Open recent ▸* with *Clear the list*.
- **Unsaved changes**: `FilesBridge::unsaved()` compares the configuration (with the experiment form's settings) to a snapshot taken when it was last
  opened, saved or replaced by a scenario, so editing a value back clears the flag. `Main.qml` asks when the exit dialog opens (Ctrl+Q, the close
  button, Android Back from Simulate): *Save changes?* with **Cancel / Don't save / Save**. Save writes to the current file or opens the Save as dialog and
  exits when the file is written (`configSaved`); a cancelled dialog or a failed write (`askCancelled`) returns to the question. Without edits the old
  "Exit the app?" appears. Esc closes the exit dialog.
- **Native menu bar** (`cpp/app/desktop/NativeMenuBar.qml`, `Qt.labs.platform`): File (open, open recent, save, save as, runs, new from scenario, Quit),
  Simulation, View, Go (the seven screens, Ctrl+1 … 7) and Help (About); Quit and About carry the application-menu roles. It is in the desktop resources only
  (not in the shared QML and not in the Android build, whose import scan would not find the module) and loaded by `Shell.qml` when `files.nativeMenu` is true:
  default on macOS, never on Android and iOS, `PENDULUM_NATIVE_MENU=1` / `0` forces it on / off. While it is up, `shell.nativeMenuActive` switches off the QML
  `Shortcut` items of the keys the menu shows (Qt would call the keys ambiguous) and hides the dock's Menu button; Space, F1, F5 and F6 stay `Shortcut`s.
  **Not yet run on a Mac**: the file loads on Linux with Qt 6.4 and Labs.Platform installed (no QML warnings), but Linux has no native menu implementation to show it. If it
  misbehaves on macOS, start with `PENDULUM_NATIVE_MENU=0` for the in-app menu.

Tests (`test_files.cpp`): recent list (order, cap, clear, dropping a missing file), unsaved detection (edit, edit back, experiment settings, save, scenario, open), the
failed / cancelled save signals, the environment switch.

### Phase 4 contents

| C++ (`cpp/core/.../session`) | Python original | Notes |
|---|---|---|
| `rules` | `session/rules.py` | Loops per structure, structure changes, restoring gains, run gains, drag forces |
| `session` | `session.py`, `operations.py` | Edits return `Operation`s (a `std::variant`), applied to the simulator wherever it runs |
| `history` | `history.py` | `EditHistory<T>` |
| `sliders` | `sliders.py` | linear / log / symlog mappings, − / + steps |
| `forms` | `forms.py` | Plant, simulation, controller and experiment editors: identical fields, ranges, units, hints |
| `texts` | `texts.py` | Same strings; new: "Saturated" metric, saturation note, "current gains kept" note |
| `jobs` | `jobs.py` | `TuneWorker`, `ExperimentWorker` on `std::thread` (polled), `ReplayData` |

Checked against `session.json`: every field of the four forms, and a scripted session of 16 edits
(form edits, structure changes, LQR seeding, controller edits, restoring gains and the model, run
gains, simulation settings) – operations, resulting configuration and simulator state after each.

### Phase 2 contents

| C++ (`cpp/core`) | Python original | Notes |
|---|---|---|
| `physics/params`, `physics/model`, `physics/actuator` | `physics/params.py`, `model.py`, `fast_dynamics.py`, `actuator.py` | Reference equations plus the fast path (`rk4Step`, Cholesky) with the same operation order; fixed-capacity vectors, no heap allocation per step |
| `control/pid`, `control/multiloop` | `control/pid.py`, `multiloop.py` | `setConfig` keeps a loop's integrator when the loop at the same position (or any loop) has the same signal |
| `control/riccati`, `control/lqr` | `control/riccati.py`, `lqr_tuning.py` | Hamiltonian eigenvectors + Newton–Kleinman; agrees with both Python backends (NumPy and SciPy) to 1e-9 |
| `io/config_json` | `simulation/config.py` (plant, controller) | Same JSON format (degrees in files, radians in memory) |

### Phase 3 contents

| C++ (`cpp/core`) | Python original | Notes |
|---|---|---|
| `simulation/config`, `io/config_json` | `simulation/config.py` | Whole `AppConfig`, same JSON files (load/save) |
| `simulation/engine`, `telemetry`, `realtime` | `engine.py`, `telemetry.py`, `realtime.py` | Same step order; extra telemetry column `saturated`; `saturationFraction()` |
| `simulation/metrics`, `experiment` | `metrics.py`, `experiment.py` | Same metrics plus `saturation_pct`; experiment JSON and CSV files compatible both ways |
| `simulation/scenarios` | `scenarios.py` | The nine built-in scenarios, identical values |
| `simulation/tuning` | `tuning.py` + `tuning2.py` | One search for both apps (`TuneOptions::classic()` = desktop `robust_tune`); thread pool; current controller is a candidate |
| `simulation/rng` | NumPy generator | xoshiro256** + polar normal: same numbers on every platform |

Checked against the reference data: every trajectory and telemetry column of the 18 simulation runs,
the experiment metrics, `max_recoverable_push`, and all 26 candidate evaluations of a Python auto-tune
run (push, recovery cost, number of simulations).

Saturation (improvement 2) explains the rounding-sensitive scenarios: share of the experiment with the
command beyond the actuator limit or clipped by the controller —

| Scenario | Saturated |
|---|---|
| double_fixed_lqr | 95.8 % |
| triple_cart_lqr | 18.4 % |
| windup_demo | 2.6 % |
| single_cart_full | 1.0 % |
| others | < 0.5 % |

Auto-tune, quick preset, one core, same machine (desktop `robust_tune` vs `TuneOptions::classic()`):

| Scenario | Python | C++ |
|---|---|---|
| single_cart_full | 13.2 s, 5.12 N → 4.48 N (worse) | 0.13 s, keeps 5.12 N |
| double_cart_lqr | 23.1 s, 0.54 N → 0.46 N (worse) | 0.20 s, keeps 0.54 N |
| triple_cart_lqr | 13.9 s, 0.124 N → 0.120 N (worse) | 0.21 s, keeps 0.124 N |

Speed (`cpp/build/pendulum_bench`, physics step + controller, dt = 1 ms, same machine):

| Segments | Python | C++ | Factor |
|---|---|---|---|
| 1 | 48 k steps/s | 3.6 M steps/s | ≈ 75× |
| 2 | 29 k steps/s | 1.8 M steps/s | ≈ 61× |
| 3 | 19 k steps/s | 1.2 M steps/s | ≈ 63× |

## Phases

| # | Phase | Python source | Estimate |
|---|---|---|---|
| 0 | Build skeleton, CI, feature matrix | — | 2–3 days |
| 1 | Golden reference data | tests, scenarios | 3–4 days |
| 2 | Physics and controllers | `physics`, `control` (~1.3k lines) | 1–1.5 weeks |
| 3 | Simulation, experiments, auto-tune (thread pool) | `simulation` (~2.8k lines) | 1–1.5 weeks |
| 4 | Session layer and files (same file formats) | `session`, `ui/file_io` | 1 week |
| 5 | Qt Quick app in C++ (QML reused) | `quick/backend` (~5.4k lines), `quick/qml` | 2–3 weeks |
| 6 | Desktop features in QML (wide layout): stage 1 files, menu, shortcuts, About; stage 2 native menu bar, recent files, unsaved-changes question | `ui` | 2–3 weeks |
| 7 | Platforms and acceptance (Android, then iOS) | — | 1–1.5 weeks |
| 8 | Switch-over; Python kept only as reference | — | — |

## Feature matrix

Acceptance list for Phases 5–7. "Desktop" and "Quick" show where the feature was found in the code
(✓ yes, ~ partly / different form, — no, ? not confirmed). The columns are informational only:
by decision the C++ app implements **every row**, on the phone, tablet and wide (desktop) layout.

### Model and controller

| Feature | Desktop | Quick | Notes |
|---|---|---|---|
| Plant editor: cart on a track or fixed pivot, segments (mass, length, inertia, friction) | ✓ | ✓ | `plant_panel`, `ModelScreen.qml` |
| Actuator limit (force / torque) | ✓ | ✓ | |
| Multi-loop PID controller editor | ✓ | ✓ | `controller_panel`, `ControllerScreen.qml` |
| Reset integrators | ✓ | ✓ | |
| Seed gains from LQR | ✓ | ✓ | |
| Restore original gains | ✓ | ~ | Quick: "Reset to default" |
| Undo / redo of edits | ✓ | ✓ | `session/history`; C++: Edit bar on Controller and Model, checked in phase 6 |
| Scenarios: load built-in / save / load JSON configs | ✓ | ✓ | `configs/`, `SettingsBridge`/`ScenarioBridge` |

### Simulation and view

| Feature | Desktop | Quick | Notes |
|---|---|---|---|
| Real-time simulation, fixed `dt`, start / pause / step / reset | ✓ | ✓ | |
| Simulation settings (dt, speed, view) | ✓ | ✓ | `settings_panel`, `SettingsScreen.qml` |
| Pendulum view: zoom (wheel / pinch), fit view, trails, clear trajectories | ✓ | ✓ | C++: two-finger pinch and pan, double tap or **Fit view**, optional **Follow cart**; wheel and right / middle button on the desktop |
| Mouse / touch push | ✓ | ✓ | v2: push at the tapped point, user-set push force; C++: rubber-band punch at an angle |
| Left / right push buttons (0.1 s pulse) | ✓ | ✓ | C++: push height selectable (`Settings.pushHeight`) |
| Status tiles / readouts under the view, editable tile layout, saved layouts | — | ✓ | `TileEditor.qml` |
| Light and dark theme | ~ | ✓ | |
| Performance report / benchmark | — | ✓ | `bench`, `android_perf` |

### Graphs and analysis

| Feature | Desktop | Quick | Notes |
|---|---|---|---|
| Live telemetry plots (angles, cart, output, per-loop signals) | ✓ | ✓ | `telemetry_panel`, `GraphsScreen.qml` |
| Loop selector, time window | ✓ | ✓ | `GraphsScreen.qml`: graph choice includes the per-loop signals, window 5–60 s; checked in phase 6 |
| Wrap angles to ±180° | ✓ | ✓ | `GraphWorker` wraps angle curves and breaks the line at the jump |
| Calm Y scaling (expand fast, shrink slowly) | ✓ | ✓ | `StableScale` |
| Display smoothing (10 / 30 / 100 ms moving average) | — | ✓ | |
| Choose graphs, graph cards | ~ | ✓ | |
| Graph analyser (full-screen explorer) | — | ~ | First Android app: ✓. Specified below |

### Experiments

| Feature | Desktop | Quick | Notes |
|---|---|---|---|
| Run experiment, list of runs, before / after comparison | ✓ | ✓ | `experiment_panel`, `ExperimentsScreen.qml` |
| Metrics per run | ✓ | ✓ | `simulation/metrics` |
| Remove selected / clear all runs | ✓ | ✓ | |
| Load selected gains into controller | ✓ | ✓ | **Use gains** on a run card (undoable on the Controller screen) |
| Save / load results, export selected as CSV | ✓ | ✓ | C++, phase 6: **Save runs… / Load runs…** (same JSON as Python, loading appends) and **Export CSV** on each run card |

### Auto-tune

| Feature | Desktop | Quick | Notes |
|---|---|---|---|
| Auto-tune for robustness (largest recoverable push) | ✓ | ✓ | `tuning_dialog`, `AutotuneScreen.qml` |
| Foreground task, multi-core, progress with ETA, cancel (keep best so far) | ✓ | ✓ | C++: thread pool instead of processes |
| Live round chart (best push per round, candidates) | ✓ | ✓ | `MiniChart.qml`, checked in phase 6 |
| Choose loops to tune, Ki not forced to zero | — | ✓ | v2 |
| Gain limits: per loop / general / none | — | ✓ | v2 |
| Before / after result and "apply gains" | ✓ | ✓ | |

### Platform and files

| Feature | Desktop | Quick | Notes |
|---|---|---|---|
| System file dialogs (incl. Android `content://` URIs) | ✓ | ✓ | C++: `fileio` stages content:// documents through a temporary file; dialogs in `FileDialogs.qml` |
| Menu, keyboard shortcuts, About | ✓ | — | C++, phase 6: **Menu** button in the dock (wide layout), shortcuts everywhere, About card; on macOS the system menu bar instead (stage 2) |
| Recent files, "Save changes?" on exit | ✓ | — | C++, phase 6 stage 2 |
| Exit confirmation, "previous start did not finish" recovery | — | ✓ | Both exist in the shared `Main.qml`; on the desktop the window's close button now asks right away (Android Back still goes up one level first) |

### Graph analyser (from the first Android app)

Every graph — live telemetry, experiment runs, auto-tune charts — can be opened full-screen and
explored with the fingers (mouse and wheel on the desktop). Reference: `GraphExplorer` and
`PlotView` in `pendulum_sim/mobile/plot_view.py`, fast drawing in `mobile/graphs.py` and
`mobile/plot_math.py`.

| Feature | Notes |
|---|---|
| Open any graph full-screen by tapping it (Graphs, Experiments, Auto-tune) | Thumbnails stay non-interactive so the page scrolls |
| Pinch zoom: sideways = time, vertical = values, diagonal = both; point between the fingers stays put | Desktop: wheel = time, Shift+wheel = values |
| One-finger drag pans | |
| Double tap fits all data | Plus a **Fit** button |
| Tap = read-out cursor with the value of every curve at that time | |
| **Live on / off**: follow the running simulation or freeze the graph to study it | Freezing does not stop the simulation |
| **Now**: jump back to the newest point and resume following | |
| **Scroll on / off**: while live, a sideways drag looks back in time and keeps that offset as the run continues | |
| Zoom / value range kept while following | |
| **Image**: save the graph as PNG; **Data**: save its data as CSV | Through the system file dialog |
| Min/max downsampling to two points per pixel column | Pan and zoom stay smooth however long the recording |
| Graph strip on the Graphs page: choose graphs, time window, PID loop, remembered between starts | Plus Quick's smoothing, desktop's angle wrapping and calm Y scaling |

