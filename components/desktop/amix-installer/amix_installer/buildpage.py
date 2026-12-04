"""The Build tab: AMIX packages built on this computer from amix-userland
(build.py), the components that are new or newer than the repository served,
and the build log.  What it builds lands in the local repository, which
Serve Packages then serves."""
import json
import os
import sys
import threading
import time

import gi
gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, GLib, Gtk  # noqa: E402

from . import build, plan, preflight  # noqa: E402

LOG_LINES = 400
AMIX_CHECK_GAP = 300        # s: a pkg refresh on AMIX checks the source at most this often
SETTINGS = os.path.expanduser("~/.config/amix-installer/build.json")
STATE_TEXT = {"new": "new", "newer": "newer version", "changed": "changed since published",
              "same": "as published"}
# the badge of a row: what was updated in amix-userland since it was
# published, and what was never published
BADGE = {"newer": ("Updated", ()), "changed": ("Updated", ()), "new": ("New", ("new",))}


def show_check(parent, d, answer):
    """The requirements check's dialog (preflight.Report.dialog()): heading,
    body, the whole result below it, the responses; answer(response id)."""
    dlg = Adw.AlertDialog(heading=d["heading"], body=d["body"])
    det = Gtk.Label(label=d["details"], xalign=0, wrap=True, selectable=True)
    det.add_css_class("caption")
    det.add_css_class("monospace")
    sc = Gtk.ScrolledWindow(min_content_height=160, max_content_height=320, propagate_natural_height=True)
    sc.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
    sc.set_child(det)
    ex = Gtk.Expander(label="The whole check")
    ex.set_child(sc)
    dlg.set_extra_child(ex)
    for rid, text, style in d["responses"]:
        dlg.add_response(rid, text)
        if style == "suggested":
            dlg.set_response_appearance(rid, Adw.ResponseAppearance.SUGGESTED)
    dlg.set_default_response(d["default"])
    dlg.set_close_response(d["default"])
    dlg.connect("response", lambda _d, r: answer(r))
    dlg.present(parent)
    return dlg


def _load():
    try:
        with open(SETTINGS) as f:
            return json.load(f)
    except (OSError, ValueError):
        return {}


def _save(d):
    try:
        os.makedirs(os.path.dirname(SETTINGS), exist_ok=True)
        with open(SETTINGS, "w") as f:
            json.dump(d, f)
    except OSError:
        pass


class BuildPage(object):
    """build() the page; refresh() when the tab is shown."""

    def __init__(self, win, tabs):
        self.win = win
        self.tabs = tabs
        st = _load()
        self.source = st.get("source", build.DEFAULT_SOURCE)
        self.auto = bool(st.get("auto_build", False))
        self.last_check = 0.0
        self.rows = []              # (stem, state, ...) from build.compare
        self.changes = {}           # stem -> (date, subject): its newest commit, for updated rows
        self.chosen = set()
        self.show_all = False
        self.busy = None            # "look" or "build" while a thread runs
        self.lines = []
        self.log_path = None        # the running or last build's whole log (build.BuildLog)
        self.src_dir = None

    # -- page ----------------------------------------------------------------
    def build(self):
        tv = Adw.ToolbarView()
        hb = Adw.HeaderBar()
        hb.pack_start(self.tabs("build"))
        hb.set_title_widget(Adw.WindowTitle(title="AMIX Installer", subtitle="Build Packages"))
        tv.add_top_bar(hb)
        sc = Gtk.ScrolledWindow(vexpand=True)
        sc.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        clamp = Adw.Clamp(maximum_size=760, tightening_threshold=560)
        self.box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=24)
        for m in ("top", "bottom", "start", "end"):
            getattr(self.box, "set_margin_" + m)(28 if m in ("top", "bottom") else 16)
        clamp.set_child(self.box)
        sc.set_child(clamp)
        tv.set_content(sc)
        self.refresh()
        # at start: the source brought up to date (git pull) and compared
        # (not in a screenshot run: those show prepared states)
        if not any(k.startswith("AMIX_SHOT") for k in os.environ) and "--screenshot" not in sys.argv:
            GLib.timeout_add_seconds(2, lambda: (self.look(reason="start"), False)[1])
        return tv

    def _clear(self):
        c = self.box.get_first_child()
        while c is not None:
            n = c.get_next_sibling()
            self.box.remove(c)
            c = n

    def refresh(self):
        self._clear()
        bad = build.problems()
        # status
        st = Gtk.Box(spacing=18)
        icon = Gtk.Image.new_from_icon_name("applications-engineering-symbolic")
        icon.set_pixel_size(48)
        icon.add_css_class("dim-label" if bad else "accent")
        st.append(icon)
        col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2, hexpand=True)
        t = Gtk.Label(xalign=0, wrap=True)
        t.add_css_class("title-2")
        t.set_label("Building…" if self.busy == "build" else
                    "Checking requirements…" if self.busy == "check" else
                    "This computer cannot build yet" if bad else "Build AMIX packages here")
        col.append(t)
        sub = Gtk.Label(xalign=0, wrap=True)
        sub.add_css_class("dim-label")
        sub.set_label("; ".join(bad) + ". Build checks what is missing and offers to install it."
                      if bad else
                      "From amix-userland, with the AMIX compiler and sysroot installed on this "
                      "computer, through the same checks as every published package. What you "
                      "build goes into your own repository, which Serve Packages serves.")
        col.append(sub)
        st.append(col)
        self.box.append(st)

        pg = Adw.PreferencesGroup(title="Source",
                                  description="An amix-userland checkout on this computer, or a "
                                  "git URL (#branch or #commit after it). It is updated (git pull, "
                                  "keeping your own edits) when the installer starts, on Refresh, "
                                  "and when an Amiga runs pkg refresh against Serve Packages.")
        er = Adw.EntryRow(title="amix-userland")
        er.set_text(self.source)
        er.set_sensitive(self.busy is None)
        er.connect("changed", lambda e: setattr(self, "source", e.get_text().strip()))
        look = Gtk.Button(label="Refresh", valign=Gtk.Align.CENTER)
        look.set_sensitive(self.busy is None)
        look.connect("clicked", lambda _b: self.look())
        er.add_suffix(look)
        pg.add(er)
        ab = Adw.SwitchRow(title="Build what is newer or changed by itself",
                           subtitle="After each update of the source: the packages are published for "
                           "the next pkg update on AMIX")
        ab.set_active(self.auto)
        ab.connect("notify::active", lambda s, _p: self._set_auto(s.get_active()))
        pg.add(ab)
        self.box.append(pg)

        local = os.path.isfile(os.path.join(build.LOCAL_REPO, "pkg5.repository"))
        n_up = sum(1 for r in self.rows if r[4] in ("newer", "changed"))
        n_new = sum(1 for r in self.rows if r[4] == "new")
        counts = ""
        if self.rows and self.busy != "look":
            counts = ("%d updated since published, %d new. " % (n_up, n_new)) if n_up or n_new else ""
        pg = Adw.PreferencesGroup(title="Components",
                                  description=counts
                                  + (("Compared with your repository (%s)" % build.LOCAL_REPO)
                                     if local else "Compared with the bundled repository")
                                  + ". AMIX packages only: the AMIX Installer itself is a host app, "
                                  "updated with pkg (OpenIndiana) or apt (Debian).")
        if self.busy == "look":
            pg.add(Adw.ActionRow(title="Looking…", subtitle="Fetching and comparing the source"))
        elif not self.rows:
            pg.add(Adw.ActionRow(title="Not compared yet",
                                 subtitle="Refresh lists what is new or newer than the repository"))
        else:
            shown = build.updated(r for r in self.rows if self.show_all or r[4] != "same")
            if not shown:
                pg.add(Adw.ActionRow(title="Everything is as published"))
            for stem, rv, sv, rev, state in shown:
                sub = "%s · source %s (revision %s) · published %s" % (STATE_TEXT[state], sv, rev, rv or "never")
                ch = self.changes.get(stem) if state in ("newer", "changed") else None
                if ch:
                    sub += "\nlast change %s: %s" % ch
                row = Adw.ActionRow(title=stem, subtitle=GLib.markup_escape_text(sub))
                if state in BADGE:
                    text, cls = BADGE[state]
                    badge = Gtk.Label(label=text, valign=Gtk.Align.CENTER)
                    for c in ("amix-badge",) + cls:
                        badge.add_css_class(c)
                    row.add_suffix(badge)
                cb = Gtk.CheckButton(valign=Gtk.Align.CENTER)
                cb.set_active(stem in self.chosen)
                cb.set_sensitive(self.busy is None)
                cb.connect("toggled", self._toggle, stem)
                row.add_prefix(cb)
                row.set_activatable_widget(cb)
                pg.add(row)
            sw = Adw.SwitchRow(title="Show all components")
            sw.set_active(self.show_all)
            sw.connect("notify::active", lambda s, _p: (setattr(self, "show_all", s.get_active()),
                                                         self.refresh()))
            pg.add(sw)
        self.box.append(pg)

        bar = Gtk.Box(spacing=12, halign=Gtk.Align.END)
        b = Gtk.Button(label="Build %d" % len(self.chosen) if self.chosen else "Build")
        b.add_css_class("suggested-action")
        b.add_css_class("pill")
        # missing tools do not grey it out: the requirements check names
        # them and offers to install them
        b.set_sensitive(bool(self.chosen) and self.busy is None)
        b.connect("clicked", lambda _b: self.start_build())
        bar.append(b)
        self.box.append(bar)

        pg = Adw.PreferencesGroup(title="Log",
                                  description=("The whole log: %s" % self.log_path) if self.log_path
                                  else "Each build also writes its whole log to %s" % build.LOG_DIR)
        frame = Gtk.Frame()
        self.logview = Gtk.TextView(editable=False, cursor_visible=False, monospace=True)
        self.logview.set_wrap_mode(Gtk.WrapMode.NONE)
        for m in ("top", "bottom", "left", "right"):
            getattr(self.logview, "set_" + m + "_margin")(10)
        self.logview.get_buffer().set_text("\n".join(self.lines) if self.lines else "Nothing built yet.")
        lsc = Gtk.ScrolledWindow(min_content_height=220)
        lsc.set_child(self.logview)
        frame.set_child(lsc)
        pg.add(frame)
        self.box.append(pg)

    def _toggle(self, cb, stem):
        (self.chosen.add if cb.get_active() else self.chosen.discard)(stem)
        self.refresh()

    # -- work ----------------------------------------------------------------
    def _log(self, s):
        GLib.idle_add(self._add_line, s)

    def _add_line(self, line):
        self.lines = (self.lines + [line])[-LOG_LINES:]
        buf = self.logview.get_buffer()
        buf.set_text("\n".join(self.lines))
        self.logview.scroll_to_iter(buf.get_end_iter(), 0.0, False, 0.0, 1.0)
        return False

    def _repo(self):
        if os.path.isfile(os.path.join(build.LOCAL_REPO, "pkg5.repository")):
            return build.LOCAL_REPO
        return plan.default_repo()

    def _save(self):
        _save({"source": self.source, "auto_build": self.auto})

    def _set_auto(self, on):
        self.auto = on
        self._save()

    def look(self, reason="refresh"):
        """The source updated (git pull) and compared, in a thread; reason:
        start, refresh (the button), amix (a pkg refresh on an Amiga)."""
        if self.busy is not None:
            return
        self._save()
        self.busy = "look"
        self.last_check = time.time()
        self.refresh()

        def work():
            try:
                d = build.source_dir(self.source, self._log, update=True)
                rows = build.compare(d, self._repo())
                changes = self._changes(d, rows)
                err = None
            except (build.BuildError, OSError) as e:
                d, rows, changes, err = None, [], {}, str(e)
            GLib.idle_add(self._looked, d, rows, err, reason, changes)
        threading.Thread(target=work, daemon=True).start()

    @staticmethod
    def _changes(d, rows):
        """stem -> its newest commit, for the rows updated since published."""
        comps = build.components(d)
        out = {}
        for r in rows:
            if r[4] in ("newer", "changed") and r[0] in comps:
                ch = build.last_change(d, comps[r[0]]["dir"])
                if ch:
                    out[r[0]] = ch
        return out

    def check_from_amix(self, client):
        """Serve Packages saw an Amiga fetch the catalog (pkg refresh)."""
        if self.busy is None and time.time() - self.last_check >= AMIX_CHECK_GAP:
            self._add_line("pkg refresh from %s: checking the source" % client)
            self.look(reason="amix")
        return False

    def _looked(self, d, rows, err, reason="refresh", changes=None):
        self.busy = None
        self.src_dir = d
        self.rows = rows
        self.changes = changes or {}
        self.chosen &= {r[0] for r in rows}
        if err:
            self.win.toast(err)
            self.refresh()
            return False
        todo = [r[0] for r in rows if r[4] in ("newer", "changed")]
        if todo and reason != "refresh":
            self.win.toast("amix-userland: %d component%s newer or changed than the repository"
                           % (len(todo), "" if len(todo) == 1 else "s"))
        self.refresh()
        if todo and self.auto and not build.problems():
            self.chosen = set(todo)
            self.start_build()
        return False

    def start_build(self, stems=None, rounds=0):
        """The requirements check first (preflight): the result in the log,
        and a question when anything is missing or more is to be built;
        the build itself only after a yes (or when nothing is missing)."""
        stems = stems or sorted(self.chosen)
        self.busy = "check"
        if not rounds:
            self.lines = []
        self.refresh()
        self._add_line("Checking the requirements of %s…" % ", ".join(stems))

        def work():
            try:
                src = build.source_dir(self.src_dir or self.source, self._log)
                repo = build.ensure_local_repo(build.bundled_repo(), src, self._log)
                rep, err = preflight.build_check(src, stems, repo), None
            except (build.BuildError, OSError) as e:
                rep, err = None, str(e)
            GLib.idle_add(self._checked, stems, rep, err, rounds)
        threading.Thread(target=work, daemon=True).start()

    def _checked(self, stems, rep, err, rounds):
        if err:
            self.busy = None
            self._add_line("FAILED: " + err)
            self.win.toast(err)
            self.refresh()
            return False
        for line in rep.text().splitlines():
            self._add_line(line)
        d = rep.dialog()
        if d is None:
            self._run_build(stems, False)
            return False
        if rounds and rep.missing and not rep.unfixable():
            d["body"] = ("Still missing after the install (installed, but not where the build "
                         "looks? check PATH):\n\n" + d["body"])

        def answer(r):
            if r == "install":
                self._add_line("$ " + rep.command_text())
                self.busy = "check"
                self.refresh()

                def work():
                    ok, text = preflight.install(rep)
                    GLib.idle_add(self._installed, stems, ok, text, rounds)
                threading.Thread(target=work, daemon=True).start()
            elif r == "recheck":
                self.start_build(stems, rounds + 1)
            elif r == "go":
                self._run_build(stems, True)
            else:
                self.busy = None
                self._add_line("Not built: the requirements check was answered with %s"
                               % ("Close" if r == "close" else "Cancel"))
                self.refresh()
        show_check(self.win, d, answer)
        return False

    def _installed(self, stems, ok, text, rounds):
        self._add_line(text)
        if ok and rounds < 2:
            self.start_build(stems, rounds + 1)     # checked again: then built, or asked again
        else:
            self.busy = None
            self.win.toast(text[:1].upper() + text[1:])
            self.refresh()
        return False

    def _run_build(self, stems, add):
        self.busy = "build"
        try:
            blog = build.BuildLog(" ".join(stems))
            self.log_path = blog.path
            for line in self.lines:
                blog.write(line)
        except OSError as e:
            blog = None
            self.log_path = None
            self.lines.append("no log file: %s" % e)
        self.refresh()

        def work():
            try:
                repo, done = build.build_many(self.src_dir or self.source, stems,
                                              log=blog.tee(self._log) if blog else self._log,
                                              add_requirements=add)
                err = None
            except (build.BuildError, OSError) as e:
                repo, done, err = None, [], str(e)
            if blog:
                blog.write("FAILED: %s" % err if err else "local repository: %s" % repo)
                blog.close()
            GLib.idle_add(self._built, repo, done, err)
        threading.Thread(target=work, daemon=True).start()

    def _built(self, repo, done, err):
        self.busy = None
        if err:
            self._add_line("FAILED: " + err)
            self.win.toast("The build failed: see %s" % (self.log_path or "the log"))
        else:
            new = [f for _, f in done if f]
            self.win.toast("%d package%s published into your repository" % (len(new), "" if len(new) == 1 else "s")
                           if new else "Nothing new: the same content as published")
            self.win.serve.repo = repo          # Serve Packages serves it from now on
            self.chosen.clear()
            if self.src_dir:
                self.rows = build.compare(self.src_dir, repo)
                self.changes = self._changes(self.src_dir, self.rows)
        self.refresh()
        return False
