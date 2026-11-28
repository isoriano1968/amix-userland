"""Renders the window to PNG files without showing it to anyone (tests, docs).

Run under a virtual X server: amix-installer --screenshot DIR.
"""
import os

import gi
gi.require_version("Gtk", "4.0")
gi.require_version("Gsk", "4.0")
gi.require_version("Graphene", "1.0")
from gi.repository import Gdk, GLib, Graphene, Gsk, Gtk  # noqa: E402

from . import model  # noqa: E402

# (file name, radio choices, switches, step)
SCENES = [("%d-%s" % (i + 1, s.id), {}, {}, i) for i, s in enumerate(model.STEPS)] + [
    ("x-a2500-a2630-machine", {"mach": "a2500", "accel": "a2630"}, {}, model.step_index("machine")),
    ("x-a2500-a2630-drivers", {"mach": "a2500", "accel": "a2630"}, {}, model.step_index("drivers")),
    ("x-a1200-machine", {"mach": "a1200"}, {}, model.step_index("machine")),
    ("x-a1200-disks", {"mach": "a1200"}, {}, model.step_index("disks")),
    ("x-running-base", {"src": "run"}, {}, 0),
    ("x-single-disk-full", {"layout": "single"}, {}, model.step_index("disks")),
    ("x-running-summary", {"src": "run"}, {}, model.step_index("summary")),
    # a running AMIX, VS Code agent chosen: the card with "Just the Agent"
    ("x-running-vscode", {"src": "run"}, {"vscode": True}, model.step_index("dev")),
]
# with --source: what the image holds, real sizes, installed marks
SOURCE_SCENES = [
    ("s-base", {}, {}, 0),
    ("s-base-end", {}, {}, 0),
    ("s-disks", {}, {}, model.step_index("disks")),
    ("s-disks-single", {"layout": "single"}, {}, model.step_index("disks")),
    ("s-kernel", {}, {}, model.step_index("kernel")),
    ("s-desktop", {}, {}, model.step_index("desktop")),
    ("s-summary", {}, {}, model.step_index("summary")),
]
# with --source and AMIX_SHOT_OUT=DIR: the plan for HDF files, and a real run into DIR
RUN_SCENES = [
    ("r-summary", {"target": "file"}, {}, model.step_index("summary")),
    ("r-summary-end", {"target": "file"}, {}, model.step_index("summary")),
    ("r-done-run", {"target": "file"}, {}, model.step_index("summary")),
]


def save_png(widget, path):
    w, h = widget.get_width(), widget.get_height()
    snap = Gtk.Snapshot()
    # the window draws the page background, not its content: paint it first
    ok, bg = widget.get_root().get_style_context().lookup_color("window_bg_color")
    if not ok:
        bg = Gdk.RGBA()
        bg.parse("#fafafb")
    snap.append_color(bg, Graphene.Rect().init(0, 0, w, h))
    Gtk.WidgetPaintable.new(widget).snapshot(snap, w, h)
    node = snap.to_node()
    if node is None:
        raise RuntimeError("nothing rendered for %s" % path)
    r = Gsk.CairoRenderer()
    r.realize_for_display(widget.get_display())
    try:
        tex = r.render_texture(node, Graphene.Rect().init(0, 0, w, h))
        tex.save_to_png(path)
    finally:
        r.unrealize()


def run(win, outdir):
    os.makedirs(outdir, exist_ok=True)
    # with a source image only the scenes that show it
    scenes = list(SOURCE_SCENES if getattr(win, "source_state", None) else SCENES)
    if os.environ.get("AMIX_SHOT_NET"):
        from . import plan
        if plan.default_repo():
            scenes = [("n-net", {"src": "run"}, {}, 0), ("n-fsuae-net", {"src": "run"}, {}, 0),
                      ("n-fetch-net", {"src": "run"}, {}, 0),
                      ("n-agent-fsuae-net", {"src": "run"}, {}, 0),
                      ("n-done-fsuae-net", {"src": "run"}, {}, 0)]
    if os.environ.get("AMIX_SHOT_SERVE"):
        # the Serve Packages tab: stopped, then serving (the repository found)
        scenes = [("v-serve-off", {}, {}, 0), ("v-serve-on", {}, {}, 0)]
    if os.environ.get("AMIX_SHOT_BUILD"):
        # the Build tab: a looked-at source, one component chosen, a log
        scenes = [("v-build", {}, {}, 0)]
    if os.environ.get("AMIX_SHOT_UPDATE"):
        # the update banner over the first step, then its dialog
        scenes = [("u-banner", {}, {}, 0), ("u-dialog", {}, {}, 0)]
    out = os.environ.get("AMIX_SHOT_OUT")
    if out and getattr(win, "source_state", None):
        win.paths["out_dir"] = out
        scenes += RUN_SCENES
    dark = os.environ.get("AMIX_SHOT_DARK") == "1"
    if dark:
        from gi.repository import Adw
        Adw.StyleManager.get_default().set_color_scheme(Adw.ColorScheme.FORCE_DARK)

    def setup():
        if not scenes:
            win.get_application().quit()
            return False
        st = getattr(win, "source_state", None)
        if st and st[0] == "reading":
            GLib.timeout_add(200, setup)        # wait for the source image
            return False
        name, sel, on, step = scenes[0]
        from . import model as m
        source = st[1] if st and st[0] == "done" else None
        win.cfg = m.Config(sel=sel, on=on, source=source)
        if "-agent-" in name:
            win.cfg = m.agent_only(win.cfg)
        win.show_step(step)
        if name.startswith("v-serve"):
            win.stack.set_transition_type(Gtk.StackTransitionType.NONE)   # no half-faded shot
            win._tab_toggled(dict(win._tab_buttons)["serve"], "serve")
            if name.endswith("-on"):
                win.serve.start_serving()
                for line in (("12:02:41", "10.0.2.15", "publisher/amix/catalog/catalog.attrs", 200, 610),
                             ("12:02:44", "10.0.2.15", "publisher/amix/pkg/desktop%2Fcde/2.2.4.1...", 200, 18211),
                             ("12:03:10", "10.0.2.15", "Find on Network", "answered", 0)):
                    win.serve._log(*line)
            GLib.timeout_add(400, lambda: after_paint(serve_grab) and False)
            return False
        if name.startswith("u-"):
            from . import selfupdate
            win.updates._checked(selfupdate.Update(
                "0.9.1", "deb", "## What is new\n- **Updates**: the installer finds its own new versions.",
                "https://github.com/isoriano1968/linux-amix/releases", ("amix-installer_0.9.1-1_all.deb", "x"), "y"))
            if name == "u-dialog":
                win.updates._ask()
                GLib.timeout_add(600, lambda: after_paint(shot_dialog) and False)
            else:
                GLib.timeout_add(400, lambda: after_paint(grab) and False)
            return False
        if name.startswith("v-build"):
            win.stack.set_transition_type(Gtk.StackTransitionType.NONE)
            win._tab_toggled(dict(win._tab_buttons)["build"], "build")
            b = win.builder
            b.rows = [("sysutils/amixtop", "2,2.1-1", "2", "3.1", "changed"),
                      ("library/zlib", "1.3.1,2.1-5", "1.3.2", "6", "newer"),
                      ("demos/halloween", None, "1", "7", "new")]
            b.changes = {"sysutils/amixtop": ("2026-11-20", "amixtop: the load average from the kernel"),
                         "library/zlib": ("2026-11-18", "zlib 1.3.2")}
            b.chosen = {"sysutils/amixtop"}
            b.lines = ["sysroot: library/amixc99 2,2.1-14", "sysroot: library/ncurses 6.5,2.1-9.1",
                       "== building sysutils/amixtop", "amix-cpu-scan: 1 files, none with 68040/060-only instructions",
                       "published pkg://amix/sysutils/amixtop@2,2.1-3.1:20261120T193000Z"]
            b.refresh()
            GLib.timeout_add(400, lambda: after_paint(grab) and False)
            return False
        if name.endswith("-end"):
            after_paint(to_end)
        elif name.endswith("-run"):
            from . import plan
            win._run_plan(plan.make_plan(win.cfg, win.paths))
            GLib.timeout_add(500, wait_run)
        elif name.endswith("-net"):
            # the network install page for a running system (servers start, then stop)
            from . import plan
            win._net_page(plan.NetInstall("", plan.default_repo()), real=True,
                          emu=name.endswith("fsuae-net"))
            if "-done-" in name:
                # an agent-only install that came to its end
                for m in ("step 1: the system: UNIX_System_V amigaunix 4.0 2.1c 0800430 Amiga m68k",
                          "step 5: the clock: sysutils/setclk, the time from this computer",
                          "foundation sysutils/setclk installed",
                          "step 6: packages: developer/vscode-agent (alone)",
                          "VS Code agent: developer/vscode-agent installed",
                          "step 8: removing the bootstrap", "DONE"):
                    win.net.reported("msg", m)
                GLib.timeout_add(1500, lambda: after_paint(net_grab) and False)
            elif name.endswith("fetch-net"):
                # AMIX in the middle of the base set: the bar while pkg fetches
                for m in ("step 5: foundation: clock, base packages, syslogd",
                          "foundation sysutils/setclk installed",
                          "installing gnu/gnu-tools: 44 files, 2401 KB from this computer"):
                    win.net.reported("msg", m)
                for n in range(17):
                    win.net.served(23000)
                GLib.timeout_add(700, lambda: after_paint(net_grab) and False)
            else:
                GLib.timeout_add(300, lambda: after_paint(net_grab) and False)
        else:
            after_paint(grab)
        return False

    def net_grab():
        grab()
        win._net_stop()
        return False

    def serve_grab():
        grab()
        win.serve.stop()
        return False

    def after_paint(then):
        """Call then() once the window has painted the new page (a fixed
        delay is not enough: a big page can take longer to lay out)."""
        clock = win.get_frame_clock()
        state = {"id": None, "done": False}

        def painted(*_a):
            if state["done"]:
                return
            state["done"] = True
            clock.disconnect(state["id"])
            GLib.timeout_add(150, then)
        state["id"] = clock.connect("after-paint", painted)
        win.queue_draw()

    def wait_run():
        if win.run_title.get_text() not in ("Done", "Stopped"):
            return True
        after_paint(grab)
        return False

    def to_end():
        adj = win.scroller.get_vadjustment()
        adj.set_value(adj.get_upper() - adj.get_page_size())
        after_paint(grab)
        return False

    def grab():
        name = scenes.pop(0)[0]
        path = os.path.join(outdir, name + (".dark" if dark else "") + ".png")
        save_png(win.get_content(), path)
        print(path)
        GLib.idle_add(setup)
        return False

    def shot_dialog():
        # an AdwDialog is drawn inside the window, above its content
        name = scenes.pop(0)[0]
        path = os.path.join(outdir, name + (".dark" if dark else "") + ".png")
        save_png(win, path)
        print(path)
        GLib.idle_add(setup)
        return False

    GLib.timeout_add(800, setup)
