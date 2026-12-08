"""The Qt Quick app's backend objects, offscreen and without QML (skipped without PySide6).

Each edit made through a bridge must reach the physics host as the shared session's
operations, so the simulation it runs is exactly the one the core would run. The
reference is a local ``Simulator`` with the same operations applied
(``pendulum_sim.session.apply``), stepped the same number of steps.
"""

from __future__ import annotations

import copy
import os
import time

import numpy as np
import pytest

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
pytest.importorskip("PySide6")

from PySide6.QtCore import QSettings  # noqa: E402
from PySide6.QtGui import QGuiApplication  # noqa: E402

from pendulum_sim.session import apply  # noqa: E402
from pendulum_sim.simulation import Simulator, scenario  # noqa: E402


@pytest.fixture(scope="module")
def app(tmp_path_factory):
    app = QGuiApplication.instance() or QGuiApplication([])
    QSettings.setDefaultFormat(QSettings.Format.IniFormat)
    QSettings.setPath(QSettings.Format.IniFormat, QSettings.Scope.UserScope,
                      str(tmp_path_factory.mktemp("quick-settings")))
    app.setOrganizationName("pendulum-sim-quick-tests")
    return app


@pytest.fixture
def bridges(app):
    from pendulum_sim.quick.backend.graphs import GraphsBridge
    from pendulum_sim.quick.backend.parameters import ControllerBridge, ModelBridge
    from pendulum_sim.quick.backend.simulation import SimulationBridge

    sim = SimulationBridge(scenario("triple_cart_lqr"), "thread")
    model, controller = ModelBridge(sim), ControllerBridge(sim)
    graphs = GraphsBridge(sim)
    sent: list[tuple] = []
    forward = sim.apply_operations
    sim.apply_operations = lambda ops: (sent.extend(ops), forward(ops))   # record what reaches the host
    yield sim, model, controller, graphs, sent
    graphs.timer.stop()
    sim.shutdown()


def _wait(predicate, timeout=5.0):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        QGuiApplication.processEvents()
        if predicate():
            return True
        time.sleep(0.005)
    return False


def _host_state(sim):
    """Stop the host and step a fixed number of steps there (deterministic comparison)."""
    sim.pause()
    sim.reset()
    assert _wait(lambda: sim.source.stats()["t"] == 0.0)
    sim.source.send("steps", 300)
    assert _wait(lambda: sim.source.stats()["steps"] >= 300 and sim.source.stats()["t"] > 0)
    _wait(lambda: False, 0.05)
    row = np.zeros_like(sim.row)
    sim.source.read(row, wall=float("inf"))
    return row


def _reference(config, ops_log):
    local = Simulator(copy.deepcopy(config))
    for op in ops_log:
        local = apply(local, op)
    local.reset()
    for _ in range(300):
        local.step()
    return local


def test_edits_reach_the_host_as_session_operations(bridges):
    sim, model, controller, _graphs, sent = bridges
    original = copy.deepcopy(sim.session.config)
    model._edit_plant("seg1.mass", 0.12)                  # plain parameter
    controller.seedLqr()                                  # LQR seeding for the new plant
    model._edit_simulation("noise_angle", 0.0)
    kinds = [op[0] for op in sent]
    assert "plant" in kinds and "controller" in kinds and "simulation" in kinds
    assert sim.session.config.plant.segments[1].mass == pytest.approx(0.12)
    # the session holds exactly the configuration the edits describe; with "uniform rod"
    # on, the editor recomputes the rod's inertia from the new mass (as the Widgets editor)
    expected = copy.deepcopy(original)
    seg = expected.plant.segments[1]
    seg.mass = 0.12
    seg.inertia = seg.mass * seg.length ** 2 / 12.0
    got = sim.session.config.plant
    assert got.segments[1].inertia == pytest.approx(seg.inertia)
    got.segments[1].inertia = seg.inertia
    assert got == expected.plant


def test_structure_change_through_the_model_bridge(bridges):
    sim, model, _controller, graphs, sent = bridges
    assert sim.segments == 3
    seen = []
    sim.structureChanged.connect(lambda: seen.append(sim.segments))
    model._edit_plant("segments", 2)
    assert sim.segments == 2 and seen == [2]
    assert sent[-1][0] == "structure"
    assert all(k in [a["key"] for a in graphs.available] for k in ("angle", "control"))
    assert len(sim.session.config.controller.loops) >= 1


def test_host_matches_the_core_after_edits(bridges):
    sim, model, controller, _graphs, sent = bridges
    original = copy.deepcopy(sim.session.config)
    model._edit_plant("cart_friction", 0.3)
    controller.seedLqr()
    row = _host_state(sim)
    local = _reference(original, [op for op in sent if op[0] != "reset_if_idle"])
    from pendulum_sim.quick.backend.sim_source import R_STATE
    n = len(local.state)
    assert np.array_equal(row[R_STATE:R_STATE + n], local.state)


def test_frame_reads_and_readouts(bridges):
    sim, *_ = bridges
    sim.start()
    assert _wait(lambda: sim.source.stats()["t"] > 0.2)
    for _ in range(5):
        sim.advance()
    assert sim.simTime > 0.0
    sim._readout_due = 0.0
    sim.advance()
    assert sim.timeText.startswith("T ")
    assert sim.angleText[0] in "+-"


def test_graph_views_only_compute_when_active(bridges):
    sim, _model, _controller, graphs, _sent = bridges
    sim.start()
    assert _wait(lambda: sim.source.stats()["t"] > 0.5)
    view = graphs.view("angle")
    view.setSize(300.0, 120.0)
    graphs.refresh()
    assert view.output is None                            # not active: nothing computed
    view.setActive(True)
    graphs.refresh()
    assert len(view.output.curves) == 3                   # θ1..θ3
    assert all(v.size > 0 and i.size > 0 for v, i in view.output.curves)
    assert [e["label"] for e in view.legend] == ["θ1", "θ2", "θ3"]
    assert view.ticks and all(0.0 <= t["y"] <= 120.0 for t in view.ticks)


def test_frame_driver_paces_vsyncs(bridges):
    from pendulum_sim.quick.backend.frames import FrameDriver

    sim, *_ = bridges
    frames = FrameDriver(sim, 120.0, "60")
    shown = []
    sim.frame.connect(lambda: shown.append(1))
    for _ in range(8):
        frames.vsync()
    assert frames.vsyncs == 8 and len(shown) == 4
    frames.set_mode("120")
    for _ in range(4):
        frames.vsync()
    assert len(shown) == 8
    frames.shutdown()


def test_graphs_refresh_on_shown_frames_at_the_graph_rate(bridges):
    from pendulum_sim.quick.backend.frames import FrameDriver

    sim, _model, _controller, graphs, _sent = bridges
    frames = FrameDriver(sim, 120.0, "120")
    frames.attach_graphs(graphs)
    assert not graphs.timer.isActive()
    calls = []
    graphs.refresh = lambda: calls.append(time.perf_counter())
    graphs.rateHz = 25
    t = 100.0
    for _ in range(120):                                  # one second of frames at 120 fps
        graphs.on_frame(t)
        t += 1 / 120
    assert 24 <= len(calls) <= 26
    frames.shutdown()


def test_settings_theme_is_remembered(app):
    from pendulum_sim.quick.backend.settings import SettingsBridge

    s = SettingsBridge()
    s.theme = "dark"
    assert s.isDark
    s.override_theme("light")                             # command-line override: not saved
    assert not s.isDark
    assert SettingsBridge().theme == "dark"
    SettingsBridge().theme = "system"


def test_settings_follow_cart_is_remembered(app):
    from pendulum_sim.quick.backend.settings import SettingsBridge

    s = SettingsBridge()
    s.followCart = True
    assert SettingsBridge().followCart
    SettingsBridge().followCart = False
    assert not SettingsBridge().followCart


class _DictStore(dict):
    def get(self, key, default=None):
        return super().get(key, default)

    def set(self, key, value):
        self[key] = value


def test_panel_default_layout_values_and_graph_tile(bridges):
    from pendulum_sim.quick.backend.panel import PanelBridge

    sim, _model, _controller, graphs, _sent = bridges
    panel = PanelBridge(sim, graphs, _DictStore())
    kinds = [t["type"] for t in panel.tiles]
    assert kinds == ["value"] * 4 + ["graph"]                 # the layout the screen had before
    ids = [t["id"] for t in panel.tiles]
    assert [[t["id"] for t in row] for row in panel.rows] == [ids[0:2], ids[2:4], ids[4:5]]
    assert panel.rows[2][0]["view"] is panel.view(ids[4])           # graph tiles carry their view
    sim.start()
    assert _wait(lambda: sim.source.stats()["t"] > 0.5)
    panel.on_frame(1e9)
    values = panel.values
    theta = panel.tiles[0]
    assert theta["unit"] == "°" and values[theta["id"]][0] in "+-"
    graph_id = panel.tiles[4]["id"]
    view = panel.view(graph_id)
    view.setSize(300.0, 200.0)
    view.setActive(True)
    graphs.refresh()
    assert len(view.output.curves) == 2 and view.unit == "°" and view.unitRight == "m"
    assert view.ticks and view.ticksRight
    assert len(view.ranges()) == 2


def test_panel_editing_and_layouts(bridges):
    from pendulum_sim.quick.backend.panel import PanelBridge

    sim, _model, _controller, graphs, _sent = bridges
    store = _DictStore()
    panel = PanelBridge(sim, graphs, store)
    panel.editing = True
    status = panel.add("status")
    assert panel.tiles[-1]["type"] == "status" and panel.status[status]
    assert panel.status[status][0]["label"] == "Scenario"
    panel.selected = status
    panel.update(status, {"show_gains": False})
    assert all(r["label"] in ("Scenario", "Controller") for r in panel.status[status])
    panel.move(status, 0)
    assert panel.tiles[0]["id"] == status
    assert panel.saveAs("Mine")
    panel.remove(status)
    assert panel.selected == "" and len(panel.tiles) == 5
    panel.load("Mine")
    assert panel.layoutName == "Mine" and panel.tiles[0]["type"] == "status"
    panel.editing = False
    assert panel.selected == ""
    again = PanelBridge(sim, graphs, store)                     # persisted
    assert again.layoutName == "Mine" and again.tiles[0]["type"] == "status"
    again.reset()
    assert [t["type"] for t in again.tiles] == ["value"] * 4 + ["graph"]


def test_undo_redo_reset_of_controller_and_model(bridges):
    sim, model, controller, _graphs, _sent = bridges
    kp0 = sim.session.config.controller.loops[0].kp
    controller._edit("loop0.kp", kp0 + 5.0)
    assert controller.canUndo and sim.session.config.controller.loops[0].kp == kp0 + 5.0
    controller.undo()
    assert sim.session.config.controller.loops[0].kp == kp0 and controller.canRedo
    controller.redo()
    assert sim.session.config.controller.loops[0].kp == kp0 + 5.0
    controller.restoreGains()                                 # Reset
    assert sim.session.config.controller.loops[0].kp == kp0
    controller.undo()
    assert sim.session.config.controller.loops[0].kp == kp0 + 5.0

    mass0 = sim.session.config.plant.cart_mass
    model._edit_plant("cart_mass", mass0 * 2)
    assert model.canUndo and sim.session.config.plant.cart_mass == mass0 * 2
    model.undo()
    assert sim.session.config.plant.cart_mass == mass0
    assert model.plantModel.form.values["cart_mass"] == mass0  # the form follows
    model.redo()
    model.reset()
    assert sim.session.config.plant.cart_mass == mass0


def test_experiments_run_compare_and_use_gains(bridges):
    from pendulum_sim.quick.backend.experiments import ExperimentsBridge

    sim, _model, controller, _graphs, _sent = bridges
    ex = ExperimentsBridge(sim, controller)
    ex._model.apply("duration", 0.5)

    def finish():
        ex.run()
        assert ex.running
        assert _wait(lambda: (ex._poll() or True) and not ex.running, 30.0)

    finish()
    kp = sim.session.config.controller.loops[0].kp
    controller._edit("loop0.kp", kp * 1.5)
    finish()
    runs = ex.runs
    assert [r["name"] for r in runs] == ["Run 1", "Run 2"] and runs[1]["color"] == 1
    assert {p["key"] for p in ex.plots} >= {"angle", "error", "effort"}
    assert all(len(p["series"]) == 2 for p in ex.plots)
    tol = ex.form.get("tolerance")
    assert ex.plots[1]["hlines"] == [tol, -tol]
    ex.toggleVisible(0)
    assert all(len(p["series"]) == 1 for p in ex.plots)
    ex.useGains(0)
    assert sim.session.config.controller.loops[0].kp == kp
    ex.remove(0)
    assert len(ex.runs) == 1 and ex.runs[0]["color"] == 1      # colours stay with their run


def test_autotune_hold_option_and_note(bridges):
    from pendulum_sim.quick.backend.autotune import AutotuneBridge
    from pendulum_sim.simulation.tuning2 import TuningResult2

    sim, _model, controller, _graphs, _sent = bridges
    at = AutotuneBridge(sim, controller)
    assert at.options["hold"] is False and at.hasCart
    at.setOptions({**at.options, "hold": True})
    assert at._tune_options().hold is True
    res = TuningResult2(controller=sim.session.config.controller, weights=None, max_push=1.0,
                        baseline_max_push=1.0, recommended_push=0.5, evaluations=3, elapsed=1.0,
                        hold=True, hold_residual=0.02, baseline_hold_residual=0.97, held="cart position")
    assert "97 % → 2 %" in at._notes(res)
    at.setOptions({**at.options, "hold": False})                  # the stored default stays off


def test_folding_a_section_keeps_the_list_and_pages_filter_sections(bridges):
    """Unfolding inserts only that section's rows (no reset: the list keeps its scroll
    position); a sub-page shows only its sections and starts from a reset."""
    _sim, model, controller, _graphs, _sent = bridges
    form = model.plantModel
    events = {"reset": 0, "inserted": 0, "removed": 0}
    form.modelReset.connect(lambda: events.__setitem__("reset", events["reset"] + 1))
    form.rowsInserted.connect(lambda *a: events.__setitem__("inserted", events["inserted"] + 1))
    form.rowsRemoved.connect(lambda *a: events.__setitem__("removed", events["removed"] + 1))

    from pendulum_sim.quick.backend.formmodel import ROLE_IDS

    def keys():
        return [form.data(form.index(i), ROLE_IDS["key"]) for i in range(form.rowCount())]

    rows = form.rowCount()
    form.setExpanded("seg1", True)                       # folded by default
    assert _wait(lambda: form.rowCount() > rows)
    assert events == {"reset": 0, "inserted": 1, "removed": 0}
    assert keys().index("seg2") > keys().index("seg1")   # rows after it kept their order
    form.setExpanded("seg1", False)
    assert _wait(lambda: form.rowCount() == rows)
    assert events["removed"] == 1 and events["reset"] == 0

    form.setSections(["seg*"])
    assert events["reset"] == 1
    assert "seg0" in keys() and not {"pendulum", "cart", "actuator"} & set(keys())
    form.setSections([])
    assert "pendulum" in keys()

    ctrl = controller.model
    ctrl.setSections(["loop*"])
    loop_keys = [ctrl.data(ctrl.index(i), ROLE_IDS["key"]) for i in range(ctrl.rowCount())
                 if ctrl.data(ctrl.index(i), ROLE_IDS["rowType"]) == "section"]
    assert loop_keys and all(k.startswith("loop") for k in loop_keys)
    ctrl.setSections([])


def test_a_graph_view_stays_active_while_any_item_shows_it(bridges):
    """A card being replaced must not switch off the view its successor shows."""
    _sim, _model, _controller, graphs, _sent = bridges
    view = graphs.view("angle")
    old, new = object(), object()
    view.setActive(True, old)
    view.setActive(True, new)
    view.setActive(False, old)                  # the old card's teardown
    assert view.active
    view.setActive(False, new)
    assert not view.active
