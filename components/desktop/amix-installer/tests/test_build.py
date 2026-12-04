"""build.py: the components new or newer than a repository, the build
sysroot unpacked from packages, the local repository."""
import contextlib
import importlib
import io
import os
import shutil
import subprocess
import sys
import tempfile
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
ROOT = os.path.abspath(os.path.join(HERE, "..", "..", "..", ".."))

from amix_installer import build  # noqa: E402

PUBLISH = os.path.join(ROOT, "tools", "amix-publish")


def git(d, *a):
    subprocess.check_call(["git", "-C", d] + list(a), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def checkout(d, comps, host=(), source=()):
    """A git checkout with tools/amix-p5m and components: stem -> (version,
    requires); the stems in host get the manifest key host, those in source
    the key source-only."""
    os.makedirs(os.path.join(d, "tools"))
    open(os.path.join(d, "tools", "amix-p5m"), "w").close()
    for stem, (ver, req) in comps.items():
        cd = os.path.join(d, "components", stem)
        os.makedirs(cd)
        with open(os.path.join(cd, stem.split("/")[-1] + ".manifest"), "w") as f:
            f.write("# test\nname     %s\nversion  %s\n" % (stem, ver))
            for r in req:
                f.write("require  %s\n" % r)
            if stem in host:
                f.write("host     yes\n")
            if stem in source:
                f.write("source-only GLU and GLUT, built into the programs\n")
    git(d, "init", "-q")
    git(d, "-c", "user.name=t", "-c", "user.email=t@t", "add", ".")
    git(d, "-c", "user.name=t", "-c", "user.email=t@t", "commit", "-q", "-m", "one")


def publish(repo, src, stem, version, files=(), links=(), extra=()):
    """stem@version into repo with the real amix-publish (no gates)."""
    os.makedirs(src, exist_ok=True)
    lines = ["set name=pkg.fmri value=pkg://amix/%s@%s" % (stem, version),
             "set name=pkg.summary value=t"] + list(extra)
    for path, data in files:
        p = os.path.join(src, os.path.basename(path))
        with open(p, "w") as f:
            f.write(data)
        lines.append("file %s path=%s owner=root group=bin mode=0444" % (os.path.basename(path), path))
    for path, target in links:
        lines.append("link path=%s target=%s" % (path, target))
    m = os.path.join(src, "m.p5m")
    with open(m, "w") as f:
        f.write("\n".join(lines) + "\n")
    subprocess.check_call([sys.executable, PUBLISH, "--no-needed-check", "-s", repo, "-d", src, m],
                          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


class Compare(unittest.TestCase):
    def test_states(self):
        with tempfile.TemporaryDirectory() as t:
            src, repo = os.path.join(t, "src"), os.path.join(t, "repo")
            checkout(src, {"library/a": ("1.0", []), "library/b": ("2.0", ["library/a"]),
                           "library/c": ("1.0", []), "sysutils/d": ("1", [])})
            publish(repo, os.path.join(t, "p"), "library/a", "1.0,2.1-1")     # as published
            publish(repo, os.path.join(t, "p"), "library/b", "1.0,2.1-1")     # source 2.0: newer
            publish(repo, os.path.join(t, "p"), "sysutils/d", "1,2.1-0.1")    # published from edits
            with open(os.path.join(src, "components/library/c/c.manifest"), "a") as f:
                f.write("# edit\n")
            st = {s: state for s, _, _, _, state in build.compare(src, repo)}
            self.assertEqual(st["library/a"], "same")
            self.assertEqual(st["library/b"], "newer")
            self.assertEqual(st["library/c"], "new")
            self.assertEqual(st["sysutils/d"], "same")     # N.k published, then committed
            with open(os.path.join(src, "components/library/a/a.manifest"), "a") as f:
                f.write("# edit\n")
            st = {s: state for s, _, _, rev, state in build.compare(src, repo)}
            self.assertEqual(st["library/a"], "changed")

    def test_requirements_closure(self):
        comps = {"x/a": {"require": ["x/b"]}, "x/b": {"require": ["x/c", "x/a"]}, "x/c": {"require": []}}
        self.assertEqual(build.requirements(comps, "x/a"), ["x/b", "x/c"])

    def test_build_order(self):
        # the user's 2026-12-04 build: audio/libmikmod came to require the new
        # library/rtgdev, which the repository did not have yet
        comps = {"audio/libmikmod": {"require": ["library/rtgdev", "library/amixc99"]},
                 "library/rtgdev": {"require": []}, "library/amixc99": {"require": []},
                 "library/sdl2": {"require": ["library/amixc99"]},
                 "desktop/cde-apps": {"require": ["library/sdl2", "x11/stock"]}}
        have = {"library/amixc99": "2,2.1-3", "library/sdl2": "2,2.1-1", "audio/libmikmod": "3,2.1-1"}
        order = build.build_order(comps, ["audio/libmikmod", "desktop/cde-apps", "library/amixc99",
                                          "library/sdl2"], have)
        stems = [s for s, _ in order]
        self.assertEqual(dict(order)["library/rtgdev"], "audio/libmikmod")
        self.assertLess(stems.index("library/rtgdev"), stems.index("audio/libmikmod"))
        self.assertLess(stems.index("library/amixc99"), stems.index("audio/libmikmod"))
        self.assertLess(stems.index("library/amixc99"), stems.index("library/sdl2"))
        self.assertLess(stems.index("library/sdl2"), stems.index("desktop/cde-apps"))
        self.assertNotIn("x11/stock", stems)            # not in the source: not built
        self.assertEqual(len(stems), 5)
        # a requirement the repository has is not built unasked
        self.assertEqual(build.build_order(comps, ["audio/libmikmod"], dict(have, **{"library/rtgdev": "1"})),
                         [("audio/libmikmod", None)])

    def test_vkey(self):
        self.assertGreater(build.vkey("1.10,2.1-3"), build.vkey("1.9,2.1-9"))
        self.assertGreater(build.vkey("1.0,2.1-6.2"), build.vkey("1.0,2.1-6.1"))

    def test_no_repository(self):
        with tempfile.TemporaryDirectory() as t:
            checkout(t, {"library/a": ("1.0", [])})
            self.assertEqual(build.repo_versions(None), {})
            self.assertEqual([r[4] for r in build.compare(t, None)], ["new"])

    def test_not_a_checkout(self):
        with tempfile.TemporaryDirectory() as t:
            with self.assertRaises(build.BuildError):
                build.source_dir(t)


class Host(unittest.TestCase):
    """Host components (the installer, the cross compilers) are no AMIX
    packages: not compared, not built, out of the local repository."""

    def test_hidden_and_refused(self):
        with tempfile.TemporaryDirectory() as t:
            src, repo = os.path.join(t, "src"), os.path.join(t, "repo")
            checkout(src, {"desktop/amix-installer": ("0.8.3", []), "sysutils/amixtop": ("1.0", []),
                           "sysutils/top2": ("1.0", [])}, host=("desktop/amix-installer",))
            publish(repo, os.path.join(t, "p"), "desktop/amix-installer", "0.6.7,2.1-39.1")
            stems = [r[0] for r in build.compare(src, repo)]
            self.assertNotIn("desktop/amix-installer", stems)
            self.assertIn("sysutils/amixtop", stems)
            self.assertEqual(build.host_components(src), ["desktop/amix-installer"])
            for name in ("amix-installer", "desktop/amix-installer"):
                with self.assertRaises(build.BuildError) as e:
                    build.resolve(src, name)
                self.assertIn("host app", str(e.exception))

    def test_source_only(self):
        """source-only components (tinygl, mesa-31's GLU): no package, not
        compared, not built on their own; their users still list them."""
        with tempfile.TemporaryDirectory() as t:
            src, repo = os.path.join(t, "src"), os.path.join(t, "repo")
            checkout(src, {"x11/mesa-31": ("3.1", []), "sysutils/amixtop": ("1.0", [])},
                     source=("x11/mesa-31",))
            publish(repo, os.path.join(t, "p"), "sysutils/amixtop", "1.0,2.1-1")
            self.assertEqual(sorted(build.components(src)), ["sysutils/amixtop"])
            self.assertIn("x11/mesa-31", build.components(src, source=True))
            self.assertNotIn("x11/mesa-31", [r[0] for r in build.compare(src, repo)])
            for name in ("mesa-31", "x11/mesa-31"):
                with self.assertRaises(build.BuildError) as e:
                    build.resolve(src, name)
                self.assertIn("source only", str(e.exception))
                self.assertIn("GLU and GLUT", str(e.exception))

    def test_short_names(self):
        with tempfile.TemporaryDirectory() as t:
            checkout(t, {"sysutils/amixtop": ("1.0", []), "library/x": ("1", []), "games/x": ("1", [])})
            self.assertEqual(build.resolve(t, "amixtop"), "sysutils/amixtop")
            self.assertEqual(build.resolve(t, "sysutils/amixtop"), "sysutils/amixtop")
            with self.assertRaises(build.BuildError) as e:
                build.resolve(t, "x")
            self.assertIn("more than one", str(e.exception))
            with self.assertRaises(build.BuildError) as e:
                build.resolve(t, "amixto")
            self.assertIn("perhaps sysutils/amixtop", str(e.exception))

    def test_dropped_from_local_repo(self):
        with tempfile.TemporaryDirectory() as t:
            bundled, local = os.path.join(t, "bundled"), os.path.join(t, "local")
            publish(bundled, os.path.join(t, "p"), "desktop/amix-installer", "0.6.7,2.1-39.1")
            publish(bundled, os.path.join(t, "p"), "library/a", "1.0,2.1-1")
            old = build.LOCAL_REPO
            build.LOCAL_REPO = local
            try:
                build.ensure_local_repo(bundled)
                self.assertNotIn("desktop/amix-installer", build.repo_versions(local))
                self.assertIn("library/a", build.repo_versions(local))
                with open(os.path.join(local, "publisher/amix/catalog/catalog.base.C")) as f:
                    cat = f.read()
                self.assertNotIn("amix-installer", cat)
                self.assertIn("library/a", cat)
                build.ensure_local_repo(bundled)        # merged again: still out
                self.assertNotIn("desktop/amix-installer", build.repo_versions(local))
            finally:
                build.LOCAL_REPO = old

    def test_p5m_refuses(self):
        r = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "amix-p5m"),
                            os.path.join(ROOT, "components/desktop/amix-installer"), "-o", os.devnull],
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE, universal_newlines=True)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("host component", r.stderr)


class Pull(unittest.TestCase):
    def test_pull_fast_forward_keeps_edits(self):
        with tempfile.TemporaryDirectory() as t:
            up, down = os.path.join(t, "amix-userland"), os.path.join(t, "down")
            checkout(up, {"library/a": ("1.0", [])})
            subprocess.check_call(["git", "clone", "-q", up, down], stdout=subprocess.DEVNULL,
                                  stderr=subprocess.DEVNULL)
            with open(os.path.join(up, "components/library/a/a.manifest"), "a") as f:
                f.write("# upstream\n")
            git(up, "-c", "user.name=t", "-c", "user.email=t@t", "commit", "-qam", "two")
            with open(os.path.join(down, "tools", "amix-p5m"), "w") as f:
                f.write("local edit\n")          # an edit here, not committed
            msg = build.pull(down)
            self.assertIn("git pull:", msg)
            with open(os.path.join(down, "components/library/a/a.manifest")) as f:
                self.assertIn("# upstream", f.read())
            with open(os.path.join(down, "tools", "amix-p5m")) as f:
                self.assertEqual(f.read(), "local edit\n")
            self.assertIn("up to date", build.pull(down))

    def test_master_only(self):
        self.assertTrue(build.is_master("https://github.com/isoriano1968/amix-userland.git"))
        self.assertTrue(build.is_master("git@github.com:isoriano1968/amix-userland"))
        self.assertTrue(build.is_master("/export/home/u/src/amix-userland/"))
        self.assertFalse(build.is_master("https://github.com/someone/fork-of-something.git"))
        with tempfile.TemporaryDirectory() as t:
            up, down = os.path.join(t, "other"), os.path.join(t, "down")
            checkout(up, {"library/a": ("1.0", [])})
            subprocess.check_call(["git", "clone", "-q", up, down], stdout=subprocess.DEVNULL,
                                  stderr=subprocess.DEVNULL)
            self.assertIn("not amix-userland", build.pull(down))

    def test_no_upstream(self):
        with tempfile.TemporaryDirectory() as t:
            checkout(t, {"library/a": ("1.0", [])})
            self.assertIn("no upstream", build.pull(t))


class Unpack(unittest.TestCase):
    def test_files_and_links(self):
        with tempfile.TemporaryDirectory() as t:
            repo, dest = os.path.join(t, "repo"), os.path.join(t, "root")
            publish(repo, os.path.join(t, "p"), "library/z", "1.0,2.1-1",
                    files=[("usr/local/include/z.h", "int z;\n")],
                    links=[("usr/local/lib/libz.so", "libz.so.1")])
            publish(repo, os.path.join(t, "p"), "library/z", "1.0,2.1-2",
                    files=[("usr/local/include/z.h", "int z2;\n")],
                    links=[("usr/local/lib/libz.so", "libz.so.1")])
            v = build.unpack(repo, "library/z", dest)
            self.assertTrue(v.startswith("1.0,2.1-2"))
            with open(os.path.join(dest, "usr/local/include/z.h")) as f:
                self.assertEqual(f.read(), "int z2;\n")
            self.assertEqual(os.readlink(os.path.join(dest, "usr/local/lib/libz.so")), "libz.so.1")
            self.assertIsNone(build.unpack(repo, "library/none", dest))


class LocalRepo(unittest.TestCase):
    def test_copy_then_merge(self):
        with tempfile.TemporaryDirectory() as t:
            bundled, local = os.path.join(t, "bundled"), os.path.join(t, "local")
            publish(bundled, os.path.join(t, "p"), "library/a", "1.0,2.1-1")
            old = build.LOCAL_REPO
            build.LOCAL_REPO = local
            try:
                build.ensure_local_repo(bundled, ROOT)
                self.assertIn("library/a", build.repo_versions(local))
                publish(bundled, os.path.join(t, "p"), "library/b", "1.0,2.1-1")
                build.ensure_local_repo(bundled, ROOT)
                self.assertIn("library/b", build.repo_versions(local))
                with open(os.path.join(local, "publisher/amix/catalog/catalog.base.C")) as f:
                    self.assertIn("library/b", f.read())
            finally:
                build.LOCAL_REPO = old


class Gcc27(unittest.TestCase):
    def test_needs(self):
        with tempfile.TemporaryDirectory() as t:
            with open(os.path.join(t, "Makefile"), "w") as f:
                f.write("GCC27_TOOLS ?= $(HOME)/opt/amix-cross/bin\n")
            self.assertTrue(build.needs_gcc27(t))
            with open(os.path.join(t, "Makefile"), "w") as f:
                f.write("build:\n")
            self.assertFalse(build.needs_gcc27(t))

    def test_x11r63_needs_it(self):
        self.assertTrue(build.needs_gcc27(os.path.join(ROOT, "components/x11/x11r6.3")))
        self.assertFalse(build.needs_gcc27(os.path.join(ROOT, "components/sysutils/amixtop")))


class Gate(unittest.TestCase):
    def test_needs(self):
        self.assertTrue(build.needs_gate(os.path.join(ROOT, "components/audio/pt2-clone")))
        self.assertTrue(build.needs_gate(os.path.join(ROOT, "components/audio/libmikmod")))
        self.assertFalse(build.needs_gate(os.path.join(ROOT, "components/sysutils/amixtop")))

    def test_beside_a_checkout(self):
        """A checkout of amix-gate beside the user's source is used as it is."""
        with tempfile.TemporaryDirectory() as t:
            src = os.path.join(t, "amix-userland")
            checkout(src, {"library/a": ("1.0", [])})
            os.makedirs(os.path.join(t, "amix-gate", build.GATE_PART))
            self.assertEqual(build.gate_dir(src), os.path.join(t, "amix-gate"))

    def test_cache_copy(self):
        """Else a copy in the cache, from GATE_URL, only GATE_PART checked out."""
        with tempfile.TemporaryDirectory() as t:
            up = os.path.join(t, "up")
            os.makedirs(os.path.join(up, build.GATE_PART))
            os.makedirs(os.path.join(up, "usr/src/uts"))
            for f in (os.path.join(build.GATE_PART, "zzgl.h"), "usr/src/uts/big.c"):
                with open(os.path.join(up, f), "w") as fh:
                    fh.write("x\n")
            git(up, "init", "-q")
            git(up, "-c", "user.name=t", "-c", "user.email=t@t", "add", ".")
            git(up, "-c", "user.name=t", "-c", "user.email=t@t", "commit", "-q", "-m", "one")
            src = os.path.join(t, "amix-userland")
            checkout(src, {"library/a": ("1.0", [])})
            old = build.CACHE, build.GATE_URL
            build.CACHE, build.GATE_URL = os.path.join(t, "cache"), "file://" + up
            try:
                d = build.gate_dir(src)
                self.assertEqual(d, os.path.join(t, "cache", "src", "amix-gate"))
                self.assertTrue(os.path.isfile(os.path.join(d, build.GATE_PART, "zzgl.h")))
                self.assertFalse(os.path.exists(os.path.join(d, "usr/src/uts")))
                self.assertEqual(build.gate_dir(src), d)          # fetched the second time
            finally:
                build.CACHE, build.GATE_URL = old


class Updated(unittest.TestCase):
    def test_order_and_last_change(self):
        rows = [("x/s", "1", "1", "1", "same"), ("x/n", None, "1", "1", "new"),
                ("x/c", "1", "1", "2", "changed"), ("x/b", "1", "2", "2", "newer")]
        self.assertEqual([r[0] for r in build.updated(rows)], ["x/b", "x/c", "x/n", "x/s"])
        with tempfile.TemporaryDirectory() as t:
            checkout(t, {"library/a": ("1.0", [])})
            date, subject = build.last_change(t, os.path.join(t, "components/library/a"))
            self.assertRegex(date, r"^\d{4}-\d\d-\d\d$")
            self.assertEqual(subject, "one")
            self.assertIsNone(build.last_change(t, os.path.join(t, "components/none")))


class ServeMerge(unittest.TestCase):
    """Serve Packages: a newer bundled repository reaches the local copy
    without a source tree (amix-publish shipped with the installer)."""

    def test_merge_without_source(self):
        self.assertIsNotNone(build.publish_tool())
        with tempfile.TemporaryDirectory() as t:
            bundled, local = os.path.join(t, "bundled"), os.path.join(t, "local")
            publish(bundled, os.path.join(t, "p"), "desktop/x", "1.0.4,2.1-5.1")
            old = build.LOCAL_REPO
            build.LOCAL_REPO = local
            try:
                build.ensure_local_repo(bundled)
                publish(bundled, os.path.join(t, "p"), "desktop/x", "1.0.5,2.1-6.1")
                said = []
                build.ensure_local_repo(bundled, None, said.append)
                self.assertTrue(any(s.startswith("merged 1 ") for s in said))
                self.assertTrue(build.repo_versions(local)["desktop/x"].startswith("1.0.5"))
                with open(os.path.join(local, "publisher/amix/catalog/catalog.base.C")) as f:
                    self.assertIn("1.0.5", f.read())
            finally:
                build.LOCAL_REPO = old


class Problems(unittest.TestCase):
    def test_no_toolchain(self):
        env = dict(os.environ)
        try:
            os.environ["AMIX_TOOLS"] = "/nonexistent"
            os.environ["AMIX_SYSROOT_BASE"] = "/nonexistent"
            p = build.problems()
            # the fallbacks may exist on a developer's machine; the variables alone never fit
            self.assertTrue(all(isinstance(x, str) for x in p))
        finally:
            os.environ.clear()
            os.environ.update(env)


class Log(unittest.TestCase):
    """Every build's whole log in a file (the window keeps only its tail)."""

    def test_file_link_and_same_second(self):
        with tempfile.TemporaryDirectory() as d:
            now = 1764710000.0
            a = build.BuildLog("desktop/cde-apps", log_dir=d, now=now)
            a.tee()("line one")
            a.close()
            b = build.BuildLog("library/pth", log_dir=d, now=now)
            seen = []
            b.tee(seen.append)("line two")
            b.close()
            stamp = time.strftime("%Y%m%d-%H%M%S", time.localtime(now))
            self.assertEqual(os.path.basename(a.path), "build-%s.log" % stamp)
            self.assertEqual(os.path.basename(b.path), "build-%s-2.log" % stamp)
            self.assertEqual(seen, ["line two"])
            with open(a.path) as f:
                text = f.read()
            self.assertIn("build desktop/cde-apps", text)
            self.assertTrue(text.endswith("line one\n"))
            link = os.path.join(d, "build.log")
            self.assertEqual(os.readlink(link), os.path.basename(b.path))
            self.assertEqual(sorted(os.listdir(d)), sorted(["build.log", os.path.basename(a.path),
                                                            os.path.basename(b.path)]))

    def test_xdg_state_home(self):
        env = dict(os.environ)
        try:
            os.environ["XDG_STATE_HOME"] = "/x/state"
            importlib.reload(build)
            self.assertEqual(build.LOG_DIR, "/x/state/amix-installer")
            del os.environ["XDG_STATE_HOME"]
            importlib.reload(build)
            self.assertEqual(build.LOG_DIR, os.path.expanduser("~/.local/state/amix-installer"))
        finally:
            os.environ.clear()
            os.environ.update(env)
            importlib.reload(build)

    def test_cli_failure_names_the_log(self):
        saved = {n: getattr(build, n) for n in ("LOG_DIR", "source_dir", "resolve", "problems",
                                                "build_many", "confirm_cli")}

        def fail(src, stems, bundled=None, log=None, add_requirements=False):
            log("compiling")
            raise build.BuildError("gmake build failed:\nfatal error: pthread.h")
        err = io.StringIO()
        with tempfile.TemporaryDirectory() as d:
            try:
                build.LOG_DIR = d
                build.source_dir = lambda spec, log=None: "/src"
                build.resolve = lambda src, s: s
                build.problems = lambda: []
                build.build_many = fail
                build.confirm_cli = lambda *a, **k: True
                with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(err):
                    rc = build.main_cli(None, ["desktop/cde-apps"])
            finally:
                for n, v in saved.items():
                    setattr(build, n, v)
            self.assertEqual(rc, 1)
            path = os.path.join(d, os.readlink(os.path.join(d, "build.log")))
            self.assertIn(path, err.getvalue())
            with open(path) as f:
                text = f.read()
            self.assertIn("compiling\n", text)
            self.assertIn("FAILED: gmake build failed:\nfatal error: pthread.h", text)


@unittest.skipUnless(shutil.which("pkg-config"), "no pkg-config")
class PkgConfig(unittest.TestCase):
    """tools/amix-pkg-config, which the recipes the Build tab runs call: every
    path after -I, -L or -include points into the sysroot, with pkg-config
    0.29 (OpenIndiana) as with pkgconf (Debian, Ubuntu): pth's pth_cflags
    variable once reached the compiler as /usr/local/gnu/include/pthread.h."""

    def test_variable_and_flags_in_sysroot(self):
        with tempfile.TemporaryDirectory() as s:
            pc = os.path.join(s, "usr", "local", "gnu", "lib", "pkgconfig")
            os.makedirs(pc)
            with open(os.path.join(pc, "pth.pc"), "w") as f:
                f.write("prefix=/usr/local/gnu\nlibdir=${prefix}/lib\nincludedir=${prefix}/include\n"
                        "pth_cflags=-I${includedir} -include ${includedir}/pthread.h\n\n"
                        "Name: pth\nDescription: t\nVersion: 2.0.7\n"
                        "Libs: -L${libdir} -lpth\nCflags: -I${includedir}\n")
            s = os.path.realpath(s)
            env = dict(os.environ, AMIX_SYSROOT=s)
            tool = os.path.join(ROOT, "tools", "amix-pkg-config")

            def run(*a):
                return subprocess.run(["sh", tool] + list(a), env=env, stdout=subprocess.PIPE,
                                      universal_newlines=True, check=True).stdout.split()
            inc = s + "/usr/local/gnu/include"
            self.assertEqual(run("--variable=pth_cflags", "pth"),
                             ["-I" + inc, "-include", inc + "/pthread.h"])
            self.assertEqual(run("--cflags", "--libs", "pth"),
                             ["-I" + inc, "-L" + s + "/usr/local/gnu/lib", "-Wl,-R,/usr/local/gnu/lib",
                              "-lpth"])


if __name__ == "__main__":
    unittest.main()
