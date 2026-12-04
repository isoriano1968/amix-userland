"""preflight.py: the requirements check before any build or install, and
the dialog model the window shows (0.9.8: nothing is installed or built
unasked; 0.9.7 added library/rtgdev to a build without a word)."""
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
import urllib.parse

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
sys.path.insert(0, HERE)

from amix_installer import build, kernel, model, plan, preflight  # noqa: E402
from test_build import checkout  # noqa: E402


def exe(d, name, text="#!/bin/sh\nexit 0\n"):
    os.makedirs(d, exist_ok=True)
    p = os.path.join(d, name)
    with open(p, "w") as f:
        f.write(text)
    os.chmod(p, 0o755)
    return p


def fake_repo(d, versions):
    """An IPS repository layout with stem -> version, as repo_versions reads it."""
    for stem, v in versions.items():
        q = os.path.join(d, "publisher", "amix", "pkg", urllib.parse.quote(stem, safe=""))
        os.makedirs(q)
        open(os.path.join(q, urllib.parse.quote(v + ":20261204T000000Z", safe="")), "w").close()
    open(os.path.join(d, "pkg5.repository"), "w").close()
    return d


class Result(object):
    def __init__(self, rc=0, out=""):
        self.returncode, self.stdout = rc, out


class Env(unittest.TestCase):
    """A temporary bin directory (the PATH of the check), the AMIX
    toolchain and base sysroot where build.py looks."""

    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="preflight-")
        self.bin = os.path.join(self.tmp, "bin")
        for n in ("git", "curl", "patch", "python3", "gcc", "g++", "bison", "flex"):
            exe(self.bin, n)
        exe(self.bin, "gmake", "#!/bin/sh\necho 'GNU Make 4.4.1'\n")
        tools = os.path.join(self.tmp, "m68k", "bin")
        exe(tools, "m68k-elf-gcc")
        sysroot = os.path.join(self.tmp, "sysroot")
        os.makedirs(os.path.join(sysroot, "etc"))
        open(os.path.join(sysroot, build.SYSROOT_MARK), "w").close()
        self.env = dict(os.environ)
        os.environ.update(AMIX_TOOLS=tools, AMIX_SYSROOT_BASE=sysroot)
        self.saved_free = preflight.free_mb

    def tearDown(self):
        os.environ.clear()
        os.environ.update(self.env)
        preflight.free_mb = self.saved_free
        shutil.rmtree(self.tmp, ignore_errors=True)

    def mask(self, *names):
        """PATH without names: a copy of the bin directory, as the user
        path test does (nothing uninstalled)."""
        d = os.path.join(self.tmp, "masked")
        shutil.rmtree(d, ignore_errors=True)
        shutil.copytree(self.bin, d)
        for n in names:
            os.remove(os.path.join(d, n))
        return d


class HostOs(unittest.TestCase):
    def rel(self, text):
        d = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, d)
        p = os.path.join(d, "os-release")
        with open(p, "w") as f:
            f.write(text)
        return (p,)

    def test_kinds(self):
        self.assertEqual(preflight.host_os(self.rel('NAME="OpenIndiana Hipster"\n'), "SunOS"), "oi")
        self.assertEqual(preflight.host_os(self.rel("ID=ubuntu\nID_LIKE=debian\n"), "Linux"), "debian")
        self.assertEqual(preflight.host_os(self.rel("ID=linuxmint\nID_LIKE=\"ubuntu debian\"\n"),
                                           "Linux"), "debian")
        self.assertEqual(preflight.host_os(self.rel("ID=fedora\n"), "Linux"), "other")
        self.assertEqual(preflight.host_os((), "Darwin"), "other")


class Find(Env):
    def test_path_masking(self):
        t = preflight.TOOLS["bison"]
        self.assertTrue(preflight.find(t, self.bin))
        self.assertIsNone(preflight.find(t, self.mask("bison")))

    def test_gnu_make_only(self):
        d = os.path.join(self.tmp, "bsd")
        exe(d, "make", "#!/bin/sh\necho 'bmake 2024'\n")
        self.assertIsNone(preflight.find(preflight.TOOLS["gmake"], d))
        self.assertTrue(preflight.find(preflight.TOOLS["gmake"], self.bin))

    def test_all_alternatives(self):
        t = preflight.TOOLS["autotools"]
        d = os.path.join(self.tmp, "auto")
        exe(d, "autoconf")
        exe(d, "automake")
        self.assertIsNone(preflight.find(t, d))          # libtoolize lacks
        exe(d, "libtoolize")
        self.assertIn("autoconf", preflight.find(t, d))


class Scan(unittest.TestCase):
    def test_recipe_words(self):
        self.assertEqual(preflight.scan_text("\tcd build && bison -y -d gram.y\n\tflex -l lex.l\n"),
                         {"bison", "flex"})
        # its own name (gnu/bison builds bison), paths and file names are no tools
        self.assertEqual(preflight.scan_text("COMPONENT_NAME = bison\nSTAGE = share/bison\n", "bison"), set())
        self.assertEqual(preflight.scan_text("STAGE_REMOVE = lib/cmake share/aclocal\n"
                                             "\trm -f data/meson.build\n"), set())

    def test_comments(self):
        # a recipe's comment names what its imake runs underneath (desktop/cde)
        self.assertEqual(preflight.scan_text("# host cc, flex and bison build imake\n"), {"flex", "bison"})
        # the C compiler only from what the recipe runs
        self.assertEqual(preflight.scan_text("# configure takes what cc -E prints\n"), set())
        self.assertEqual(preflight.scan_text("HOST_CC ?= gcc\n"), {"cc"})
        self.assertEqual(preflight.scan_text("\tcc -O2 -o x x.c\n"), {"cc"})
        self.assertEqual(preflight.scan_text("CC=m68k-elf-gcc\n\tm68k-elf-cc x.c\n"), set())


class ComponentTools(unittest.TestCase):
    def setUp(self):
        self.src = tempfile.mkdtemp(prefix="src-")
        self.addCleanup(shutil.rmtree, self.src)
        os.makedirs(os.path.join(self.src, "make-rules"))
        for n in ("shared.mk", "meson.mk", "z3660.mk", "unpack.mk"):
            open(os.path.join(self.src, "make-rules", n), "w").close()
        with open(os.path.join(self.src, "make-rules", "z3660.mk"), "w") as f:
            f.write("Z3660_COMMIT = 50e98e01dbd3\nZ3660_URL = https://example.org/$(Z3660_COMMIT).tar.gz\n"
                    "ARM_GNU_VERSION = 14.2.rel1\nARM_GNU_NAME = arm-gnu-$(ARM_GNU_VERSION)\n"
                    "ARM_GNU_URL = https://example.org/$(ARM_GNU_NAME).tar.xz\n")

    def comp(self, stem, text):
        d = os.path.join(self.src, "components", stem)
        os.makedirs(d)
        with open(os.path.join(d, "Makefile"), "w") as f:
            f.write(text)
        return d

    def test_rules(self):
        d = self.comp("library/zstd", "include ../../../make-rules/shared.mk\n"
                                      "include ../../../make-rules/meson.mk\n")
        self.assertEqual(preflight.component_tools(d, self.src), {"meson", "ninja"})

    def test_arm_compiler(self):
        d = self.comp("demos/xmas", "include ../../../make-rules/z3660.mk\n"
                                    "build: $(Z3660_TREE)\n\t$(MAKE) ARM=$(ARM) Z3660=$(Z3660)\n")
        self.assertEqual(preflight.component_tools(d, self.src), {"arm"})
        # the pinned Arm GNU Toolchain is downloaded instead
        d2 = self.comp("video/ffmpeg-core1", "include ../../../make-rules/z3660.mk\n"
                                             "build: $(ARM_GNU_TREE) $(Z3660_TREE)\n\tPATH=$(ARM_GNU):x\n")
        self.assertEqual(preflight.component_tools(d2, self.src), set())
        what = [w for w, _u, _d in preflight.component_downloads(d2, self.src)]
        self.assertTrue(any("Arm GNU Toolchain 14.2.rel1" in w for w in what))
        self.assertTrue(any("Z3660 firmware" in w for w in what))

    def test_downloads(self):
        d = self.comp("audio/libmikmod",
                      "COMPONENT_NAME = libmikmod\nCOMPONENT_VERSION = 3.3.13\n"
                      "COMPONENT_ARCHIVE = $(COMPONENT_NAME)-$(COMPONENT_VERSION).tar.gz\n"
                      "COMPONENT_URL = https://example.org/mikmod/$(COMPONENT_VERSION)/$(COMPONENT_ARCHIVE)\n")
        self.assertEqual(preflight.component_downloads(d, self.src)[0][:2],
                         ("libmikmod-3.3.13.tar.gz", "https://example.org/mikmod/3.3.13/libmikmod-3.3.13.tar.gz"))
        open(os.path.join(d, "libmikmod-3.3.13.tar.gz"), "w").close()
        self.assertEqual(preflight.component_downloads(d, self.src), [])

    def test_real_recipes(self):
        """The tools of a few real amix-userland recipes."""
        root = os.path.abspath(os.path.join(HERE, "..", "..", "..", ".."))
        c = os.path.join(root, "components")
        if not os.path.isdir(os.path.join(c, "x11", "twm")):
            self.skipTest("not in amix-userland")
        self.assertTrue({"bison", "flex"} <= preflight.component_tools(os.path.join(c, "x11", "twm"), root))
        self.assertIn("cc", preflight.component_tools(os.path.join(c, "x11", "x11r6.3"), root))
        self.assertNotIn("bison", preflight.component_tools(os.path.join(c, "gnu", "bison"), root))


class BuildCheck(Env):
    def setUp(self):
        Env.setUp(self)
        self.src = os.path.join(self.tmp, "src")
        checkout(self.src, {"audio/libmikmod": ("3.3.13", ["library/rtgdev", "library/amixc99"]),
                            "library/rtgdev": ("1.0", []), "library/amixc99": ("2", []),
                            "x11/twm": ("1.0", ["library/amixc99"]),
                            "games/lost": ("1", ["library/gone"])})
        with open(os.path.join(self.src, "components", "x11", "twm", "Makefile"), "w") as f:
            f.write("build:\n\tcd build && bison -y -d gram.y\n\tflex -l -o lex.c lex.l\n")
        self.repo = fake_repo(os.path.join(self.tmp, "repo"), {"library/amixc99": "2,2.1-3",
                                                               "audio/libmikmod": "3.3.13,2.1-1"})
        preflight.free_mb = lambda p: 100000

    def check(self, stems, path=None, host="oi", run=None):
        rep = preflight.build_check(self.src, stems, self.repo, host=host, path=path or self.bin,
                                    run=run or (lambda *a, **k: Result(1)), sizes=run is not None)
        rep.pkexec = "/usr/bin/pkexec"
        return rep

    def test_ready(self):
        rep = self.check(["x11/twm"])
        self.assertTrue(rep.ready(), rep.text())
        self.assertIsNone(rep.dialog())
        self.assertEqual(rep.from_repo, ["library/amixc99"])
        self.assertIn("Everything needed is here.", rep.text())

    def test_added_requirement_is_asked(self):
        # the user's 2026-12-04 build: libmikmod came to require library/rtgdev
        rep = self.check(["audio/libmikmod"])
        self.assertEqual(rep.builds, [("library/rtgdev", "audio/libmikmod"), ("audio/libmikmod", None)])
        self.assertFalse(rep.ready())
        d = rep.dialog()
        self.assertEqual(d["heading"], "Build 1 more component?")
        self.assertIn("library/rtgdev (for audio/libmikmod)", d["body"])
        self.assertIn("Build order: library/rtgdev, audio/libmikmod", d["body"])
        self.assertEqual([r[0] for r in d["responses"]], ["cancel", "go"])
        self.assertEqual(d["default"], "cancel")

    def test_missing_tool_asks_with_command(self):
        rep = self.check(["x11/twm"], path=self.mask("bison"))
        self.assertEqual([m.id for m in rep.missing], ["bison"])
        self.assertIn("x11/twm", rep.missing[0].why)
        d = rep.dialog()
        self.assertEqual(d["heading"], "Install 1 missing package?")
        self.assertIn("pkexec pkg install developer/parser/bison", d["body"])
        self.assertIn("never sees or keeps your password", d["body"])
        self.assertEqual([r[0] for r in d["responses"]], ["cancel", "install"])
        self.assertEqual(rep.command()[0], "/usr/bin/pkexec")
        self.assertEqual(rep.command()[2:], ["install", "developer/parser/bison"])

    def test_debian_command_and_sizes(self):
        def run(argv, **k):
            self.assertEqual(argv[:3], ["apt-cache", "show", "--no-all-versions"])
            return Result(0, "Package: bison\nInstalled-Size: 2300\nSize: 750000\n\n"
                             "Package: flex\nInstalled-Size: 1000\nSize: 300000\n")
        rep = self.check(["x11/twm"], path=self.mask("bison", "flex"), host="debian", run=run)
        rep.pkexec = "/usr/bin/pkexec"
        self.assertEqual(rep.command()[2:], ["install", "-y", "bison", "flex"])
        self.assertEqual(rep.missing[0].size, "download 732.4 KB, installed 2.2 MB")
        self.assertIn("pkexec apt-get install -y bison flex", rep.dialog()["body"])

    def test_oi_sizes_and_unavailable(self):
        def run(argv, **k):
            return Result(1, "          Name: developer/lexer/flex\n          Size: 1.20 MB\n")
        rep = self.check(["x11/twm"], path=self.mask("bison", "flex"), run=run)
        flex = [m for m in rep.missing if m.id == "flex"][0]
        bison = [m for m in rep.missing if m.id == "bison"][0]
        self.assertEqual((flex.available, flex.size), (True, "1.20 MB"))
        self.assertFalse(bison.available)
        d = rep.dialog()
        self.assertEqual(d["heading"], "Cannot build yet")
        self.assertIn("not in your package sources", d["body"])
        self.assertEqual([r[0] for r in d["responses"]], ["close"])

    def test_no_pkexec_terminal(self):
        rep = self.check(["x11/twm"], path=self.mask("flex"))
        rep.pkexec = None
        d = rep.dialog()
        self.assertEqual([r[0] for r in d["responses"]], ["cancel", "recheck"])
        self.assertIn("sudo pkg install developer/lexer/flex", d["body"])

    def test_other_system_lists_only(self):
        rep = self.check(["x11/twm"], path=self.mask("flex"), host="other")
        self.assertIsNone(rep.command())
        self.assertEqual(rep.dialog()["heading"], "Cannot build yet")
        self.assertIn("install it yourself", rep.dialog()["body"])

    def test_requirement_nowhere(self):
        rep = self.check(["games/lost"])
        self.assertTrue(any("library/gone" in b for b in rep.blockers))
        self.assertEqual(rep.dialog()["heading"], "Cannot build yet")

    def test_no_cross_compiler(self):
        os.environ["AMIX_TOOLS"] = "/nonexistent"
        if build.toolchain():
            self.skipTest("an AMIX toolchain is installed here")
        rep = self.check(["x11/twm"])
        self.assertIn("amix-gcc14", [m.id for m in rep.missing])
        self.assertIn("developer/amix/gcc-14", rep.packages())

    def test_disk_space(self):
        preflight.free_mb = lambda p: 50
        rep = self.check(["x11/twm"])
        self.assertTrue(any("MB free" in b for b in rep.blockers))


class SysrootPlace(unittest.TestCase):
    def test_system_dirs_refused(self):
        root = os.path.abspath(os.path.join(HERE, "..", "..", "..", ".."))
        if not os.path.isfile(os.path.join(root, "tools", "amix-sysroot-check")):
            self.skipTest("not in amix-userland")
        # the 0.9.8 Mac test: a cache under /var/tmp made every requirement
        # "not in the sysroot"; the check names it before the build
        why = preflight.sysroot_place(root, "/var/tmp/x/.cache/amix-installer/sysroot")
        self.assertIn("/var/tmp", why)
        self.assertIn("AMIX_INSTALLER_CACHE", why)
        d = tempfile.mkdtemp(dir=os.path.expanduser("~"))
        self.addCleanup(shutil.rmtree, d)
        self.assertIsNone(preflight.sysroot_place(root, os.path.join(d, "cache", "sysroot")))


class Install(unittest.TestCase):
    def rep(self, host="debian"):
        r = preflight.Report("build", host)
        r.missing = [preflight.Missing("bison", "bison", "x11/twm", ("bison",))]
        r.pkexec = "/usr/bin/pkexec"
        return r

    def test_results(self):
        self.assertEqual(preflight.install(self.rep(), lambda *a, **k: Result(0))[0], True)
        ok, text = preflight.install(self.rep(), lambda *a, **k: Result(126))
        self.assertFalse(ok)
        self.assertIn("cancelled", text)
        ok, text = preflight.install(self.rep(), lambda *a, **k: Result(
            127, "Error creating textual authentication agent: Error opening current controlling terminal"))
        self.assertFalse(ok)
        self.assertIn("sudo apt-get install -y bison", text)
        # pkg: 4 = nothing to do (installed already)
        self.assertTrue(preflight.install(self.rep("oi"), lambda *a, **k: Result(4))[0])
        ok, text = preflight.install(self.rep(), lambda *a, **k: Result(100, "E: Unable to locate"))
        self.assertFalse(ok)
        self.assertIn("Unable to locate", text)

    def test_terminal(self):
        out = []
        self.assertEqual(preflight.ask_terminal(self.rep(), inp=lambda q: "n", out=out.append,
                                                run=lambda *a, **k: Result(0)), "stop")
        self.assertIn("bison: needed by x11/twm", out[0])
        asked = []
        self.assertEqual(preflight.ask_terminal(self.rep(), inp=lambda q: asked.append(q) or "y",
                                                out=out.append, run=lambda *a, **k: Result(0)), "again")
        self.assertIn("pkexec apt-get install -y bison", asked[0])
        self.assertEqual(preflight.ask_terminal(self.rep(), yes=True, out=out.append,
                                                run=lambda *a, **k: Result(0)), "again")
        ready = preflight.Report("build", "debian")
        self.assertEqual(preflight.ask_terminal(ready, out=out.append), "go")
        add = preflight.Report("build", "debian")
        add.builds = [("library/rtgdev", "audio/libmikmod"), ("audio/libmikmod", None)]
        self.assertEqual(preflight.ask_terminal(add, inp=lambda q: "", out=out.append), "stop")
        self.assertEqual(preflight.ask_terminal(add, inp=lambda q: "yes", out=out.append), "go")


class NoSilentAdditions(unittest.TestCase):
    """build_many builds a requirement the repository lacks only on a yes."""

    def test_refused_then_built(self):
        comps = {"audio/libmikmod": {"dir": "/x", "version": "1", "require": ["library/rtgdev"], "source": None},
                 "library/rtgdev": {"dir": "/y", "version": "1", "require": [], "source": None}}
        saved = {n: getattr(build, n) for n in ("source_dir", "resolve", "ensure_local_repo", "components",
                                                "repo_versions", "build")}
        built = []
        try:
            build.source_dir = lambda spec, log=None: "/src"
            build.resolve = lambda src, s: s
            build.ensure_local_repo = lambda b, s=None, log=None: "/repo"
            build.components = lambda src, **k: comps
            build.repo_versions = lambda repo: {}
            build.build = lambda src, s, repo, log=None: built.append(s)
            with self.assertRaises(build.BuildError) as e:
                build.build_many("/src", ["audio/libmikmod"], bundled="/b")
            self.assertIn("library/rtgdev for audio/libmikmod", str(e.exception))
            self.assertEqual(built, [])
            lines = []
            build.build_many("/src", ["audio/libmikmod"], bundled="/b", log=lines.append,
                             add_requirements=True)
            self.assertEqual(built, ["library/rtgdev", "audio/libmikmod"])
            self.assertTrue(any("as agreed" in s for s in lines))
        finally:
            for n, v in saved.items():
                setattr(build, n, v)


class InstallCheck(unittest.TestCase):
    def setUp(self):
        self.saved = (plan.default_repo, kernel.find_kit, kernel.find_ld, plan.find_pvmk)

    def tearDown(self):
        plan.default_repo, kernel.find_kit, kernel.find_ld, plan.find_pvmk = self.saved

    class Fs(object):
        installed = False

    def test_packages_for_the_plan(self):
        plan.default_repo = lambda: None
        kernel.find_kit = lambda d, line="030": None
        kernel.find_ld = lambda: None
        plan.find_pvmk = lambda: None
        cfg = model.Config(sel={"src": "hdf", "mach": "a3000", "accel": "none", "kern": "stock",
                                "boot": "pvmk", "gfx": "zz9000"})
        rep = preflight.install_check(cfg, {}, fs=self.Fs(), host="oi", sizes=False)
        ids = [m.id for m in rep.missing]
        for want in ("repository", "pvmk", "developer/amix/zz9000-kit", "amix-gcc27"):
            self.assertIn(want, ids)
        self.assertNotIn("fs-uae", ids)            # a real A3000
        uae = model.Config(sel={"src": "hdf", "mach": "uae", "boot": "stock"})
        self.assertIn("fs-uae", [m.id for m in preflight.install_check(uae, {}, fs=self.Fs(), host="oi",
                                                                         sizes=False).missing])
        self.assertIn("developer/amix/zz9000-kit", rep.packages())
        rep.pkexec = "/usr/bin/pkexec"
        d = rep.dialog()
        self.assertTrue(d["heading"].startswith("Install "))
        self.assertIn("Install and Continue", [r[1] for r in d["responses"]])

    def test_ready_shows_kits(self):
        plan.default_repo = lambda: "/repo"
        kernel.find_kit = lambda d, line="030": "/kits/" + d.id
        kernel.find_ld = lambda: "/opt/amix-cross/bin/m68k-cbm-sysv4-ld"
        plan.find_pvmk = lambda: {"image": "/usr/share/pvmk/pvmk.bin"}

        class Fs(object):
            installed = True
        cfg = model.Config(sel={"src": "hdf", "mach": "a3000", "accel": "none", "kern": "stock",
                                "boot": "pvmk", "gfx": "zz9000"})
        rep = preflight.install_check(cfg, {"out_dir": tempfile.gettempdir()}, fs=Fs(), host="debian",
                                      sizes=False)
        self.assertTrue(rep.ready(), rep.text())
        self.assertIsNone(rep.dialog())
        self.assertIn("Kernel kits: ZZ9000", rep.target)
        self.assertTrue(any(t.startswith("Output folder") for t in rep.target))


if __name__ == "__main__":
    unittest.main()
