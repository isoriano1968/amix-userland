"""The requirements check before any build or install (0.9.8): what this
computer lacks for the chosen components or the chosen machine, what will be
built besides the chosen components and in which order, what is downloaded,
and whether the disks fit.  Nothing is installed or built unasked: the
window shows the result and asks (dialog()); the command line asks on the
terminal or takes --yes.

Host tools: a component's Makefile (and the make-rules it includes) says
which tools of this computer it runs: bison and flex for a grammar, a host C
compiler for build-time helpers, cmake or meson, the font tools, the ARM
compiler of core 1's programs.  Each tool has its package per system:
OpenIndiana (pkg), Debian and Ubuntu (apt); the missing ones are installed
with the system's own authorization dialog (pkexec), never with a password
the installer sees or keeps.  Other systems: the check names what is
missing, the user installs it.

Components: the full requirement graph of the chosen ones against the
repository and the source (build.build_order): a requirement the repository
lacks and the source has is built too, before what needs it, but only after
the user said yes; one that neither has stops the build.

The target: the packages this computer needs for the plan (pvmk, the
chosen cards' kernel kits, the kernel tools, FS-UAE, the package
repository), what is downloaded (NetBSD's syssrc for the 68040/060 kernel),
and the room in the output folder."""
import os
import re
import shutil
import subprocess
import urllib.request

from . import build

# room a build needs where it works (the source's component directories,
# the cache with the build sysroot) and where the repository grows
BUILD_FREE_MB = 2048
REPO_FREE_MB = 200
HEAD_TIMEOUT = 8


class Tool(object):
    """A tool of this computer: exes is a tuple of alternatives, each a
    tuple of program names of which one must be in PATH (all alternatives
    must be met); probe, instead, a function that answers a path or None.
    oi and deb: the packages that bring it (empty: none known)."""

    def __init__(self, id, title, exes=(), oi=(), deb=(), probe=None, gnu=False):
        self.id, self.title, self.exes = id, title, exes
        self.oi, self.deb = tuple(oi), tuple(deb)
        self.probe = probe
        self.gnu = gnu                  # the program must say "GNU Make"

    def packages(self, host):
        return {"oi": self.oi, "debian": self.deb}.get(host, ())


def _gnu_make(p):
    try:
        out = subprocess.run([p, "--version"], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                             universal_newlines=True, timeout=20).stdout
    except (OSError, subprocess.SubprocessError):
        return False
    return "GNU Make" in out


TOOLS = dict((t.id, t) for t in (
    Tool("gmake", "GNU make", (("gmake", "make"),), ("developer/build/gnu-make",), ("make",), gnu=True),
    Tool("git", "git", (("git",),), ("developer/versioning/git",), ("git",)),
    Tool("curl", "curl", (("curl",),), ("web/curl",), ("curl",)),
    Tool("patch", "patch", (("gpatch", "patch"),), ("text/gnu-patch",), ("patch",)),
    Tool("python3", "Python 3", (("python3",),), ("runtime/python-39",), ("python3",)),
    Tool("pkg-config", "pkg-config", (("pkg-config", "pkgconf"),), ("developer/build/pkg-config",),
         ("pkg-config",)),
    Tool("cc", "a host C compiler (gcc)", (("gcc", "cc"),), ("developer/gcc-14",), ("gcc",)),
    Tool("cxx", "a host C++ compiler (g++)", (("g++", "c++"),), ("developer/gcc-14",), ("g++",)),
    Tool("bison", "bison", (("bison",),), ("developer/parser/bison",), ("bison",)),
    Tool("flex", "flex", (("flex",),), ("developer/lexer/flex",), ("flex",)),
    Tool("cmake", "cmake", (("cmake",),), ("developer/build/cmake",), ("cmake",)),
    Tool("meson", "meson", (("meson",),), ("developer/build/meson",), ("meson",)),
    Tool("ninja", "ninja", (("ninja", "ninja-build"),), ("developer/build/ninja",), ("ninja-build",)),
    Tool("gperf", "gperf", (("gperf",),), ("developer/gperf",), ("gperf",)),
    Tool("autotools", "autoconf, automake and libtool", (("autoconf",), ("automake",),
                                                       ("libtoolize", "glibtoolize")),
         ("developer/build/autoconf", "developer/build/automake", "developer/build/libtool"),
         ("autoconf", "automake", "libtool")),
    Tool("fonttools", "the X font tools (bdftopcf, mkfontdir)", (("bdftopcf",), ("mkfontdir",)),
         ("x11/font-utilities",), ("xfonts-utils",)),
    Tool("python311", "Python 3.11", (("python3.11",),), ("runtime/python-311",), ("python3.11",)),
    Tool("cython", "Cython", (("cython", "cython3"),), ("library/python/cython-311",), ("cython3",)),
    # the ARM compiler of core 1's programs: no OpenIndiana package
    Tool("arm", "the ARM compiler (arm-none-eabi-gcc)", (("arm-none-eabi-gcc",),), (),
         ("gcc-arm-none-eabi", "libnewlib-arm-none-eabi")),
    # the AMIX tools: not in PATH, where their packages put them
    Tool("amix-gcc14", "the AMIX cross compiler (gcc 14)", oi=("developer/amix/gcc-14",),
         deb=("amix-gcc-14",), probe=lambda path: build.toolchain()),
    Tool("amix-sysroot", "the AMIX base sysroot", oi=("developer/amix/sysroot",),
         deb=("amix-sysroot",), probe=lambda path: build.base_sysroot()),
    Tool("amix-gcc27", "gcc 2.7.2.3, the compiler AMIX was built with", oi=("developer/amix/gcc-27",),
         deb=("amix-gcc-27",), probe=lambda path: build.toolchain27()),
))

# every build: the recipes' own tools
BASE_TOOLS = ("amix-gcc14", "amix-sysroot", "gmake", "git", "curl", "patch", "python3")

# what a make-rules file brings (its text mentions more than it runs)
RULE_TOOLS = {
    "cmake.mk": ("cmake",),
    "meson.mk": ("meson", "ninja"),
    "python-ext.mk": ("python311", "cython", "meson", "ninja"),
    "netsurf.mk": ("cc",),
    "kernelkit.mk": ("amix-gcc27",),
}

# a word of a recipe, not part of a path or file name (lib/cmake, meson.build)
_W = r"(?<![\w./$(-])%s(?![\w./-])"
# (tool, pattern, also in comments): a recipe's comments name the tools its
# imake or configure runs underneath (desktop/cde, desktop/motif: flex, bison)
SCAN = (
    ("bison", _W % r"(?:bison|yacc)", True),
    ("flex", _W % r"flex", True),
    ("cxx", r"\bHOST_CXX\b|" + _W % r"c\+\+", True),
    ("fonttools", _W % r"(?:bdftopcf|mkfontdir)", True),
    ("cc", r"\bHOST_?CC\b|\bBUILD_CC\b|\bCC_BUILD\b|" + _W % r"cc", False),
    ("cmake", _W % r"cmake", False),
    ("meson", _W % r"meson", False),
    ("ninja", _W % r"ninja", False),
    ("gperf", _W % r"gperf", False),
    ("autotools", _W % r"(?:autoreconf|aclocal)", False),
    ("python311", _W % r"python3\.11", False),
)


# -- this computer ----------------------------------------------------------------

def host_os(release_files=("/etc/os-release", "/etc/release"), uname=None):
    """"oi" (OpenIndiana, illumos: pkg), "debian" (Debian, Ubuntu, Mint: apt)
    or "other" (no install command known: the check names what is missing)."""
    sysname = uname or os.uname().sysname
    text = ""
    for f in release_files:
        try:
            with open(f) as fh:
                text += fh.read().lower()
        except OSError:
            pass
    if sysname == "SunOS" or "openindiana" in text or "illumos" in text:
        return "oi"
    if sysname == "Linux" and re.search(r"^(id|id_like)=.*\b(debian|ubuntu)\b", text, re.M):
        return "debian"
    return "other"


def search_path(env=None):
    """The PATH a build runs with: /usr/gnu/bin (illumos) before the user's."""
    p = (env or os.environ).get("PATH", os.defpath)
    if os.path.isdir("/usr/gnu/bin"):
        p = "/usr/gnu/bin" + os.pathsep + p
    return p


def find(tool, path=None):
    """Where tool is (a path), or None."""
    if tool.probe:
        return tool.probe(path)
    path = path or search_path()
    found = []
    for alts in tool.exes:
        hit = None
        for name in alts:
            p = shutil.which(name, path=path)
            if p and (not tool.gnu or _gnu_make(p)):
                hit = p
                break
        if not hit:
            return None
        found.append(hit)
    return found[0] if len(found) == 1 else ", ".join(found)


# -- what a component needs -------------------------------------------------------

def _strip_comment(line):
    return line.split("#", 1)[0]


def _includes(text, comp_dir, src):
    """The files a Makefile includes: (path, is it a make-rules file)."""
    out = []
    for line in text.splitlines():
        w = _strip_comment(line).split()
        if not w or w[0] not in ("include", "-include", "sinclude"):
            continue
        for f in w[1:]:
            if "make-rules/" in f or f.startswith("$("):
                out.append((os.path.join(src, "make-rules", os.path.basename(f)), True))
            else:
                out.append((os.path.normpath(os.path.join(comp_dir, f)), False))
    return out


def _read(p):
    try:
        with open(p, errors="replace") as f:
            return f.read()
    except OSError:
        return None


def scan_text(text, own=None):
    """The tools a recipe's text names (SCAN); own: the component's own name
    (gnu/bison's recipe names bison: it builds it, it does not run it)."""
    out = set()
    for tid, pat, comments in SCAN:
        if tid == own:
            continue
        for line in text.splitlines():
            if re.search(pat, line if comments else _strip_comment(line)):
                out.add(tid)
                break
    return out


def component_tools(comp_dir, src):
    """The host tools stem's recipe runs, besides BASE_TOOLS: from its
    Makefile, the files it includes, and the make-rules it uses."""
    mk = os.path.join(comp_dir, "Makefile")
    text = _read(mk)
    if text is None:
        return set()
    own = os.path.basename(comp_dir)
    tools = scan_text(text, own)
    seen, todo = set(), _includes(text, comp_dir, src)
    while todo:
        p, rule = todo.pop(0)
        if p in seen:
            continue
        seen.add(p)
        t = _read(p)
        if t is None:
            continue
        if rule:
            tools |= set(RULE_TOOLS.get(os.path.basename(p), ()))
        else:
            tools |= scan_text(t, own)
        todo += [x for x in _includes(t, os.path.dirname(p), src) if x[1] or not rule]
    if "z3660.mk" in {os.path.basename(p) for p in seen} and re.search(r"\$\(ARM\)|\bARM=", text) \
            and "ARM_GNU" not in text:
        tools.add("arm")
    if build.needs_gcc27(comp_dir):
        tools.add("amix-gcc27")
    return tools


def make_vars(text):
    """Simple assignments of a Makefile (VAR = value, :=, ?=)."""
    out = {}
    for line in text.splitlines():
        m = re.match(r"^\s*([A-Za-z_][A-Za-z0-9_]*)\s*([:?]?=)\s*(.*?)\s*$", _strip_comment(line))
        if m and not (m.group(2) == "?=" and m.group(1) in out):
            out[m.group(1)] = m.group(3)
    return out


def expand(s, v, depth=0):
    if depth > 10 or "$" not in s:
        return s
    t = re.sub(r"\$[({]([A-Za-z_][A-Za-z0-9_]*)[)}]", lambda m: v.get(m.group(1), m.group(0)), s)
    return t if t == s else expand(t, v, depth + 1)


def component_downloads(comp_dir, src):
    """What building the component fetches that is not here yet:
    [(what, URL or None, where it goes)]."""
    text = _read(os.path.join(comp_dir, "Makefile")) or ""
    v = make_vars(text)
    out = []
    url, arc = v.get("COMPONENT_URL"), v.get("COMPONENT_ARCHIVE")
    if url and arc:
        arc, url = expand(arc, v), expand(url, v)
        if "$" not in arc and not os.path.exists(os.path.join(comp_dir, arc)):
            out.append((arc, url if "$" not in url else None, os.path.join(comp_dir, arc)))
    if re.search(r"z3660\.mk", text):
        rules = make_vars(_read(os.path.join(src, "make-rules", "z3660.mk")) or "")
        top = os.path.join(src, "build")
        if "Z3660_TREE" in text or "Z3660=" in text:
            c = rules.get("Z3660_COMMIT", "")
            dest = os.path.join(top, "z3660", "Z3660-%s.tar.gz" % c)
            if c and not os.path.isdir(os.path.join(top, "z3660", "Z3660-" + c)) and not os.path.exists(dest):
                out.append(("the Z3660 firmware sources (shanshe/Z3660 %s)" % c[:7],
                            expand(rules.get("Z3660_URL", ""), rules) or None, dest))
        if "ARM_GNU" in text:
            name = expand(rules.get("ARM_GNU_NAME", ""), rules)
            dest = os.path.join(top, "arm-gnu", name + ".tar.xz")
            if name and not os.path.isdir(os.path.join(top, "arm-gnu", name)) and not os.path.exists(dest):
                out.append(("the Arm GNU Toolchain %s" % rules.get("ARM_GNU_VERSION", ""),
                            expand(rules.get("ARM_GNU_URL", ""), rules) or None, dest))
    if build.needs_gate(comp_dir):
        beside = os.path.join(os.path.dirname(os.path.abspath(src)), "amix-gate", build.GATE_PART)
        cached = os.path.join(build.CACHE, "src", "amix-gate", ".git")
        if not os.path.isdir(beside) and not os.path.isdir(cached):
            out.append(("amix-gate's %s (a sparse git clone of a few MB)" % build.GATE_PART,
                        build.GATE_URL, os.path.dirname(cached)))
    return out


def head_size(url, opener=urllib.request.urlopen, timeout=HEAD_TIMEOUT):
    """The size of url (HTTP HEAD, redirects followed), or None."""
    if not url or not url.startswith(("http://", "https://")) or url.endswith(".git"):
        return None
    try:
        with opener(urllib.request.Request(url, method="HEAD"), timeout=timeout) as r:
            n = r.headers.get("Content-Length")
            return int(n) if n and n.isdigit() and int(n) > 0 else None
    except (OSError, ValueError):
        return None


def package_info(host, names, run=subprocess.run):
    """name -> (available in the system's package sources, size text or
    None), for the packages of the missing tools."""
    out = dict((n, (False, None)) for n in names)
    if not names:
        return out
    try:
        if host == "oi":
            r = run(["pkg", "info", "-r"] + list(names), stdout=subprocess.PIPE,
                    stderr=subprocess.DEVNULL, universal_newlines=True, timeout=180)
            cur = None
            for line in (r.stdout or "").splitlines():
                k, _, val = line.strip().partition(":")
                val = val.strip()
                if k == "Name":
                    cur = next((n for n in names if val == n or val.endswith("/" + n)), val)
                    out[cur] = (True, None)
                elif k == "Size" and cur in out:
                    out[cur] = (True, None if val.startswith("0.00") else val)
        elif host == "debian":
            r = run(["apt-cache", "show", "--no-all-versions"] + list(names), stdout=subprocess.PIPE,
                    stderr=subprocess.DEVNULL, universal_newlines=True, timeout=120)
            cur, sizes = None, {}
            for line in (r.stdout or "").splitlines():
                k, _, val = line.partition(":")
                val = val.strip()
                if k == "Package":
                    cur = val
                    out[cur] = (True, None)
                elif k in ("Size", "Installed-Size") and cur in out and val.isdigit():
                    sizes.setdefault(cur, {})[k] = int(val)
            for n, s in sizes.items():
                parts = []
                if "Size" in s:
                    parts.append("download %s" % human(s["Size"]))
                if "Installed-Size" in s:
                    parts.append("installed %s" % human(s["Installed-Size"] * 1024))
                out[n] = (True, ", ".join(parts) or None)
    except (OSError, subprocess.SubprocessError):
        pass
    return out


def human(n):
    if n is None:
        return "size not known"
    for unit, k in (("GB", 1 << 30), ("MB", 1 << 20), ("KB", 1 << 10)):
        if n >= k:
            return "%.1f %s" % (n / float(k), unit)
    return "%d bytes" % n


def free_mb(path):
    """Free MB on path's file system (its nearest existing parent), or None."""
    p = os.path.abspath(path)
    while not os.path.exists(p) and os.path.dirname(p) != p:
        p = os.path.dirname(p)
    try:
        st = os.statvfs(p)
    except OSError:
        return None
    return (st.f_bavail * st.f_frsize) >> 20


# -- the result --------------------------------------------------------------------

class Missing(object):
    """A tool or package this computer lacks: why (what needs it), its
    packages for this system, whether the package sources have them, size."""

    def __init__(self, id, title, why, packages=(), available=None, size=None):
        self.id, self.title, self.why = id, title, why
        self.packages = tuple(packages)
        self.available = available      # None: not asked yet
        self.size = size

    def line(self):
        pk = (" — package %s" % ", ".join(self.packages)) if self.packages else \
            " — no package known for this system: install it yourself"
        if self.packages and self.available is False:
            pk += " (not in your package sources)"
        sz = (", %s" % self.size) if self.size else ""
        return "%s: needed by %s%s%s" % (self.title, self.why, pk, sz)


class Report(object):
    """What the check found.  kind: "build" or "install"."""

    def __init__(self, kind, host):
        self.kind, self.host = kind, host
        self.found = []             # "what: where" lines
        self.missing = []           # [Missing]
        self.blockers = []          # what no install can fix, as sentences
        self.builds = []            # [(stem, None or the stem that requires it)], in build order
        self.from_repo = []         # requirements unpacked from the repository
        self.downloads = []         # [(what, url, size or None)]
        self.target = []            # lines about the target (space, kits)
        self.pkexec = None          # its path, when the system has it

    # what was found
    def added(self):
        return [(s, by) for s, by in self.builds if by]

    def installable(self):
        return [m for m in self.missing if m.packages and m.available is not False]

    def unfixable(self):
        return [m for m in self.missing if not m.packages or m.available is False]

    def ready(self):
        """Nothing missing, nothing in the way, nothing added unasked."""
        return not self.missing and not self.blockers and not self.added()

    def packages(self):
        out = []
        for m in self.installable():
            for p in m.packages:
                if p not in out:
                    out.append(p)
        return out

    def command(self):
        """The install command, as run: pkexec (the system's authorization
        dialog) when there is one, else sudo, which the user types in a
        terminal.  None: nothing to install, or no package manager known."""
        pk = self.packages()
        if not pk or self.host not in ("oi", "debian"):
            return None
        auth = [self.pkexec] if self.pkexec else ["sudo"]
        if self.host == "oi":
            return auth + [shutil.which("pkg") or "/usr/bin/pkg", "install"] + pk
        return auth + [shutil.which("apt-get") or "/usr/bin/apt-get", "install", "-y"] + pk

    def command_text(self):
        c = self.command()
        if not c:
            return None
        return " ".join(["pkexec" if c[0] == self.pkexec else c[0]] +
                        [os.path.basename(c[1])] + c[2:])

    def text(self):
        """The whole result, for the log and the dialog's details."""
        what = "build" if self.kind == "build" else "install"
        out = ["Requirements check (%s, %s):" % (what, {"oi": "OpenIndiana", "debian": "Debian/Ubuntu"}
                                                .get(self.host, "this system"))]
        if self.missing:
            out.append("Missing on this computer:")
            out += ["  - " + m.line() for m in self.missing]
            if self.command_text():
                out.append("  install command: " + self.command_text())
        for b in self.blockers:
            out.append("Cannot continue: " + b)
        if self.builds:
            out.append("Build order:")
            for i, (s, by) in enumerate(self.builds, 1):
                out.append("  %d. %s%s" % (i, s, (" (added: %s requires it, the repository does "
                                                  "not have it)" % by) if by else ""))
        if self.from_repo:
            out.append("From the repository (into the build sysroot): " + ", ".join(self.from_repo))
        if self.downloads:
            out.append("Downloads:")
            for what, url, size in self.downloads:
                out.append("  - %s%s (%s)" % (what, (" from " + url) if url else "", human(size)))
        out += self.target
        if self.found:
            out.append("Found:")
            out += ["  - " + f for f in self.found]
        if self.ready():
            out.append("Everything needed is here.")
        return "\n".join(out)

    def dialog(self):
        """What the window asks, or None (ready: go on).  A dict: heading,
        body, details (text()), responses [(id, label, style)], default;
        response ids: "install" (run command(), check again, go on),
        "recheck" (the user ran it in a terminal), "go" (build the added ones
        too), "cancel"/"close"."""
        go = "Build" if self.kind == "build" else "Continue"
        if self.ready():
            return None
        d = {"details": self.text(), "default": "cancel"}
        if self.blockers or self.unfixable():
            lines = self.blockers + [m.line() for m in self.unfixable()]
            d.update(heading="Cannot %s yet" % ("build" if self.kind == "build" else "install"),
                     body="\n".join("• " + x for x in lines) +
                     ("\n\nAlso missing, installable: %s." % ", ".join(m.title for m in self.installable())
                      if self.installable() else ""),
                     responses=[("close", "Close", None)], default="close")
            return d
        added = self.added()
        tail = ""
        if added:
            tail = ("\n\nBuilt too, before what needs them (the repository lacks them): %s.\n"
                    "Build order: %s." % (", ".join("%s (for %s)" % a for a in added),
                                          ", ".join(s for s, _ in self.builds)))
        if self.downloads:
            known = [z for _, _, z in self.downloads if z]
            tail += "\n\nDownloads: %d (%s)." % (
                len(self.downloads), ("%s known" % human(sum(known))) if known else "sizes not known")
        if self.missing:
            body = "This computer lacks:\n%s\n\n" % "\n".join("• " + m.line() for m in self.missing)
            if self.pkexec:
                body += ("The installer runs, with your system's authorization dialog (it never "
                         "sees or keeps your password):\n%s" % self.command_text())
                responses = [("cancel", "Cancel", None),
                             ("install", "Install and %s" % go, "suggested")]
            else:
                body += ("Run this in a terminal, then check again:\n%s" % self.command_text())
                responses = [("cancel", "Cancel", None), ("recheck", "Check Again", "suggested")]
            d.update(heading="Install %d missing package%s?" % (len(self.packages()),
                                                                 "" if len(self.packages()) == 1 else "s"),
                     body=body + tail, responses=responses)
            return d
        d.update(heading="Build %d more component%s?" % (len(added), "" if len(added) == 1 else "s"),
                 body=tail.strip(),
                 responses=[("cancel", "Cancel", None), ("go", "Build All %d" % len(self.builds),
                                                          "suggested")])
        return d


def _finish(rep, run=subprocess.run, sizes=True):
    """Package availability and sizes of the missing ones; pkexec."""
    rep.pkexec = shutil.which("pkexec")
    names = []
    for m in rep.missing:
        names += [p for p in m.packages if p not in names]
    if names and rep.host in ("oi", "debian"):
        info = package_info(rep.host, names, run) if sizes else {}
        for m in rep.missing:
            if not m.packages or not info:
                continue
            av = [info.get(p, (False, None)) for p in m.packages]
            m.available = all(a for a, _ in av)
            sz = [s for _, s in av if s]
            m.size = "; ".join(sz) if sz else None
    return rep


def _need(rep, tid, why, path, done):
    t = TOOLS[tid]
    if tid in done:
        if done[tid] is not None:
            done[tid].why += ", " + why if why not in done[tid].why else ""
        return
    p = find(t, path)
    if p:
        rep.found.append("%s: %s" % (t.title, p))
        done[tid] = None
    else:
        m = Missing(tid, t.title, why, t.packages(rep.host))
        rep.missing.append(m)
        done[tid] = m


# -- the checks --------------------------------------------------------------------

def build_check(src, stems, repo, host=None, path=None, run=subprocess.run, sizes=True,
                opener=urllib.request.urlopen):
    """The check before the Build tab (or --build) builds stems from src
    into repo."""
    rep = Report("build", host or host_os())
    path = path or search_path()
    comps = build.components(src)
    have = build.repo_versions(repo) if repo else {}
    rep.builds = build.build_order(comps, stems, have)
    run_stems = [s for s, _ in rep.builds]
    done = {}
    for tid in BASE_TOOLS:
        _need(rep, tid, "every build", path, done)
    for s in run_stems:
        for tid in sorted(component_tools(comps[s]["dir"], src)):
            _need(rep, tid, s, path, done)
    for s in run_stems:
        for r in build.requirements(comps, s) + (["library/amixc99"] if s != "library/amixc99" else []):
            if r in run_stems or r in rep.from_repo:
                continue
            if r in have:
                rep.from_repo.append(r)
            else:
                rep.blockers.append("%s requires %s, which neither the repository nor the source "
                                    "has" % (s, r))
    for s in run_stems:
        for what, url, _dest in component_downloads(comps[s]["dir"], src):
            rep.downloads.append(("%s (for %s)" % (what, s), url, head_size(url, opener) if sizes else None))
    # room where the builds work and where the repository grows
    places = [(src, BUILD_FREE_MB, "the source (the builds work in it)"),
              (build.CACHE, BUILD_FREE_MB, "the cache (the build sysroot)"),
              (repo or build.LOCAL_REPO, REPO_FREE_MB, "the repository")]
    seen = {}
    for p, mb, what in places:
        f = free_mb(p)
        if f is None:
            continue
        key = _dev(p)
        need = mb + seen.get(key, (0,))[0]
        seen[key] = (need, what)
        if f < need:
            rep.blockers.append("%s: %d MB free on its file system, a build needs %d MB (%s)"
                                % (p, f, need, what))
        else:
            rep.found.append("%s: %d MB free" % (what, f))
    why = sysroot_place(src, os.path.join(build.CACHE, "sysroot"))
    if why:
        rep.blockers.append(why)
    return _finish(rep, run, sizes)


def sysroot_place(src, d, run=subprocess.run):
    """Why the build sysroot cannot live at d, or None: the source's
    tools/amix-sysroot-check (no sysroot under /usr, /var, /tmp... of this
    computer) on d, or on its nearest existing parent (not the home itself)."""
    tool = os.path.join(src, "tools", "amix-sysroot-check")
    if not os.path.isfile(tool):
        return None
    p = os.path.abspath(d)
    while not os.path.isdir(p) and os.path.dirname(p) != p:
        p = os.path.dirname(p)
    if os.path.realpath(p) == os.path.realpath(os.path.expanduser("~")):
        return None
    try:
        r = run(["sh", tool, p], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                universal_newlines=True, timeout=30)
    except (OSError, subprocess.SubprocessError):
        return None
    if r.returncode == 0:
        return None
    return ("the build sysroot %s: %s (set AMIX_INSTALLER_CACHE to a folder in your home)"
            % (d, (r.stdout or "").strip().split(": ", 2)[-1] or "refused"))


def _dev(p):
    p = os.path.abspath(p)
    while not os.path.exists(p) and os.path.dirname(p) != p:
        p = os.path.dirname(p)
    try:
        return os.stat(p).st_dev
    except OSError:
        return p


def install_check(cfg, paths, fs=None, host=None, run=subprocess.run, sizes=True):
    """The check before disks are written or AMIX is installed: the packages
    this computer needs for cfg's plan, what is downloaded, the room in the
    output folder."""
    from . import kernel, plan
    rep = Report("install", host or host_os())
    sel = cfg.sel
    fs = fs or plan.fs_uae()

    def pk(oi, deb):
        p = {"oi": oi, "debian": deb}.get(rep.host)
        return (p,) if p else ()

    def miss(id, title, why, oi, deb):
        if not [m for m in rep.missing if m.id == id]:
            rep.missing.append(Missing(id, title, why, pk(oi, deb)))

    repo = paths.get("repo") or plan.default_repo()
    if not repo:
        # Debian: no package of its own (make repo, or a folder of one)
        miss("repository", "the AMIX package repository", "the network install",
             plan.REPO_PKG, None)
    else:
        rep.found.append("package repository: %s" % repo)
    in_place = sel.get("src") == "run"
    if not in_place:
        if sel.get("boot") == "pvmk" and not (cfg.source is not None and cfg.source.pvmk is not None):
            if plan.find_pvmk() is None:
                miss("pvmk", "pvmk, the boot loader", "the pvmk boot disk",
                     "developer/amix/pvmk", "amix-pvmk")
            else:
                rep.found.append("pvmk: %s" % plan.find_pvmk()["image"])
        if plan.kernel_built(cfg):
            ids = plan.kernel_drivers(cfg)
            line = "030" if sel.get("kern", "stock") == "stock" else "040"
            kits = []
            for i in ids:
                d = kernel.DRIVERS[i]
                k = kernel.find_kit(d, line)
                if k:
                    kits.append(d.card)
                else:
                    miss(d.package, "the %s kernel kit" % d.card, "the kernel for the %s" % d.card,
                         d.package, "amix-%s-kit" % d.id)
            if kits:
                rep.target.append("Kernel kits: %s" % ", ".join(kits))
            if line == "040":
                k040 = kernel.find_kernel040()
                if not k040:
                    miss("kernel-kit-tools", "the kernel tools (%s)" % kernel.K040_TOOL,
                         "the 68040/060 kernel", "developer/amix/kernel-kit-tools", "amix-kernel-kit-tools")
                else:
                    if not kernel.find_elf_tools(k040):
                        miss("amix-gcc14", "m68k ELF binutils and gcc", "the 68040/060 kernel",
                             "developer/amix/gcc-14", "amix-gcc-14")
                    if not kernel.find_syssrc(k040):
                        rep.downloads.append(("NetBSD 10.1's syssrc.tgz (once, for the 68040/060 "
                                              "kernel)", kernel.SYSSRC_URLS[0]
                                              if getattr(kernel, "SYSSRC_URLS", None) else None,
                                              kernel.SYSSRC_BYTES))
            if ids and not kernel.find_ld():
                miss("amix-gcc27", "the AMIX cross linker (%s)" % kernel.LINKERS[0],
                     "linking the card drivers", "developer/amix/gcc-27", "amix-gcc-27")
        out = paths.get("out_dir")
        if out:
            f = free_mb(out)
            if f is not None:
                rep.target.append("Output folder %s: %d MB free" % (out, f))
    if not in_place and sel.get("mach") == "uae":
        if not fs.installed:
            miss("fs-uae", "FS-UAE", "the network install in FS-UAE", "emulators/fs-uae", "fs-uae")
    return _finish(rep, run, sizes)


def install(rep, run=subprocess.run):
    """Run rep.command(); (True, text) or (False, why).  pkexec's 126 and
    127: the authorization was cancelled or refused; pkg's 4: nothing to do
    (installed already)."""
    cmd = rep.command()
    if not cmd:
        return False, "nothing this system's package manager can install"
    try:
        r = run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True,
                timeout=3600)
    except (OSError, subprocess.SubprocessError) as e:
        return False, "the install failed: %s" % e
    if r.returncode == 0 or (rep.host == "oi" and r.returncode == 4):
        return True, "installed: %s" % ", ".join(rep.packages())
    if cmd[0] == rep.pkexec and r.returncode in (126, 127):
        if "authentication agent" in (r.stdout or ""):
            # no desktop session's agent (a remote or virtual display)
            return False, ("no authorization dialog could be shown (no polkit agent in this "
                           "session): nothing was changed; run it in a terminal: sudo %s"
                           % " ".join([os.path.basename(cmd[1])] + cmd[2:]))
        return False, "the install was cancelled: nothing was changed"
    tail = (r.stdout or "").strip().splitlines()[-3:]
    return False, "the install failed: %s" % ("; ".join(tail) or "exit %d" % r.returncode)


def ask_terminal(rep, yes=False, inp=input, out=print, run=subprocess.run):
    """The command line's way: print the result and ask.  "go" (ready, or
    yes to the added builds), "again" (installed: check again), "stop"."""
    out(rep.text())
    d = rep.dialog()
    if d is None:
        return "go"
    if any(r[0] == "close" for r in d["responses"]):
        return "stop"
    if not yes:
        q = ("Install %s with: %s ? [y/N] " % (", ".join(rep.packages()), rep.command_text())
             if rep.missing else "Build the %d added component%s too? [y/N] "
             % (len(rep.added()), "" if len(rep.added()) == 1 else "s"))
        try:
            ans = inp(q)
        except EOFError:
            ans = ""
        if ans.strip().lower() not in ("y", "yes"):
            out("Nothing was done (--yes answers yes).")
            return "stop"
    if rep.missing:
        ok, text = install(rep, run)
        out(text)
        return "again" if ok else "stop"
    return "go"
