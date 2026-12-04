import hashlib
import os
import shutil
import stat
import struct
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
from amix_installer import kernel  # noqa: E402

BASE = list(kernel.BASE_NEEDS) + ["parinit"]
RTGFB = kernel.DRIVERS["rtgfb"].entries


def elf(text_syms=(), data_syms=(), undef=(), text=64, data=16):
    """A big-endian ELF32 relocatable with .text, .data and a symbol table:
    the global symbols the kernel checks look at, nothing else."""
    shstr = b"\0.text\0.data\0.symtab\0.strtab\0.shstrtab\0"
    off = {n: shstr.index(n.encode()) for n in (".text", ".data", ".symtab", ".strtab", ".shstrtab")}
    strtab, syms = b"\0", [b"\0" * 16]
    for names, shndx in ((text_syms, 1), (data_syms, 2), (undef, 0)):
        for n in names:
            syms.append(struct.pack(">IIIBBH", len(strtab), 0, 0, 0x10, 0, shndx))
            strtab += n.encode() + b"\0"
    symtab = b"".join(syms)
    body = [b"\0" * text, b"\0" * data, symtab, strtab, shstr]
    pos, offs = 52, []
    for b in body:
        offs.append(pos)
        pos += len(b)
    shoff = pos
    hdr = (b"\x7fELF\x01\x02\x01" + b"\0" * 9 +
           struct.pack(">HHIIIIIHHHHHH", 1, 4, 1, 0, 0, shoff, 0, 52, 0, 0, 40, 6, 5))
    sh = [b"\0" * 40]
    specs = [(".text", 1, 0), (".data", 1, 0), (".symtab", 2, 4), (".strtab", 3, 0),
             (".shstrtab", 3, 0)]
    for (n, typ, link), o, b in zip(specs, offs, body):
        sh.append(struct.pack(">IIIIIIIIII", off[n], typ, 0, 0, o, len(b), link, 0, 0,
                              16 if typ == 2 else 0))
    return hdr + b"".join(body) + b"".join(sh)


def base_kernel(**kw):
    t = [s for s in BASE if s not in ("cdevsw", "io_init")]
    return elf(text_syms=kw.get("text", t), data_syms=kw.get("data", ["cdevsw", "io_init"]))


def with_init(drv, init):
    return drv.with_info({"init": init})


class Checks(unittest.TestCase):
    def test_base_ok(self):
        kernel.check_base(base_kernel())

    def test_base_needs_the_boot_hook_when_a_driver_has_init(self):
        d = with_init(kernel.DRIVERS["rtgfb"], "rtgfbinit")
        t = [s for s in BASE if s not in ("cdevsw", "io_init", "parinit")]
        with self.assertRaisesRegex(kernel.KernelError, "parinit"):
            kernel.check_base(base_kernel(text=t), [d])
        with self.assertRaisesRegex(kernel.KernelError, "io_init"):
            kernel.check_base(base_kernel(data=["cdevsw"]), [d])
        # io_init must be the data table, not code
        with self.assertRaisesRegex(kernel.KernelError, "io_init"):
            kernel.check_base(base_kernel(text=[s for s in BASE if s != "cdevsw"] + ["io_init"],
                                          data=["cdevsw"]), [d])
        # a kit without a boot routine needs no hook (rtgfb-kit 0.1)
        kernel.check_base(base_kernel(data=["cdevsw"]), [kernel.DRIVERS["rtgfb"]])

    def test_base_refuses_port_and_relinked_kernels(self):
        t = [s for s in BASE if s not in ("cdevsw", "io_init")]
        # a port kernel takes 040-line drivers only
        with self.assertRaisesRegex(kernel.KernelError, "68040/060 port kernel; the HydraNet"):
            kernel.check_base(base_kernel(text=t + ["cputype"]),
                              [kernel.DRIVERS["hydra"].with_info({"line": "030"})])
        with self.assertRaisesRegex(kernel.KernelError, "stock 68030 kernel; the Z3660 RTG"):
            kernel.check_base(base_kernel(), [kernel.DRIVERS["z3660rtg"]])
        # conflicts=: a base with the driver built in, as a local symbol too
        rtg = kernel.DRIVERS["z3660rtg"].with_info({"line": "040", "conflicts": "zz9k_regoff_z3660"})
        kernel.check_base(base_kernel(text=t + ["cputype"]), [rtg])
        with self.assertRaisesRegex(kernel.KernelError, "Z3660 RTG driver built in already"):
            kernel.check_base(base_kernel(text=t + ["cputype", "zz9k_regoff_z3660"]), [rtg])
        va = kernel.DRIVERS["va2000"].with_info({"line": "040"})
        kernel.check_base(base_kernel(text=t + ["cputype"]), [va])
        self.assertEqual(kernel.base_line(base_kernel(text=t + ["cputype"])), "040")
        self.assertEqual(kernel.base_line(base_kernel()), "030")
        with self.assertRaisesRegex(kernel.KernelError, "already"):
            kernel.check_base(base_kernel(text=t + ["rtgfbopen"]))
        with self.assertRaisesRegex(kernel.KernelError, "linked before"):
            kernel.check_base(base_kernel(text=t + [kernel.STUB]))

    def test_result_entries_init_and_stub(self):
        kernel.check_result(elf(text_syms=RTGFB))
        with self.assertRaisesRegex(kernel.KernelError, "rtgfbmmap"):
            kernel.check_result(elf(text_syms=RTGFB[:-1]))
        d = with_init(kernel.DRIVERS["rtgfb"], "rtgfbinit")
        kernel.check_result(elf(text_syms=RTGFB + ("rtgfbinit", kernel.STUB)), [d])
        with self.assertRaisesRegex(kernel.KernelError, kernel.STUB):
            kernel.check_result(elf(text_syms=RTGFB + ("rtgfbinit",)), [d])
        with self.assertRaisesRegex(kernel.KernelError, "unresolved"):
            kernel.check_result(elf(text_syms=RTGFB, undef=["rtgfb_missing"]))

    def test_kit_info(self):
        d = kernel.DRIVERS["hydra"].with_info(
            {"id": "hydra", "major": "47", "node": "/dev/hya0", "line": "030", "init": "hydrainit",
             "entries": "hydrainfo", "streams": "yes"})
        self.assertEqual((d.node, d.major, d.init, d.entries, d.streams),
                         ("hya0", 47, "hydrainit", ("hydrainfo",), True))
        with self.assertRaises(kernel.KernelError):
            kernel.DRIVERS["hydra"].with_info({"id": "zz9000"})
        self.assertIsNone(kernel.DRIVERS["rtgfb"].with_info(None).init)

    def test_overrides(self):
        """KIT.info overrides=/keeps=/requires= (vt040, audio, paula)"""
        d = kernel.DRIVERS["vt040"].with_info(
            {"id": "vt040", "line": "040", "entries": "",
             "overrides": "DisplayScreen SelectScreen scrcon_put",
             "keeps": "DisplayScreen SelectScreen scrcon_put",
             "requires": "zz9000vtinfo zz9000vtpan zz9000vtdirty"})
        self.assertEqual(d.overrides, ("DisplayScreen", "SelectScreen", "scrcon_put"))
        self.assertEqual(d.requires[0], "zz9000vtinfo")
        with self.assertRaisesRegex(kernel.KernelError, "does not override"):
            kernel.DRIVERS["audio"].with_info({"id": "audio", "keeps": "audioinfo"})
        t = ("DisplayScreen", "SelectScreen", "scrcon_put")
        kernel.check_result(elf(text_syms=t + tuple(x + "_stock" for x in t)), [d])
        with self.assertRaisesRegex(kernel.KernelError, "DisplayScreen_stock"):
            kernel.check_result(elf(text_syms=t), [d])

    def test_int2(self):
        """the level-2 chain: aenintr first, sp@(4) passed on, hooked once"""
        src = kernel.int2_source(["hydraintr"])
        self.assertLess(src.index("jsr\taenintr"), src.index("jsr\thydraintr"))
        self.assertEqual(src.count("movel\t%sp@(4),%sp@-"), 2)
        self.assertEqual(src.count("addql\t&4,%sp"), 2)
        self.assertLess(src.index("rts"), src.index(".align\t4"))
        h = kernel.DRIVERS["hydra"].with_info({"intr": "hydraintr", "entries": "hydrainfo"})
        self.assertEqual(h.intr, "hydraintr")
        t = [x for x in BASE if x not in ("cdevsw", "io_init")]
        with self.assertRaisesRegex(kernel.KernelError, "int2_tbl"):
            kernel.check_base(base_kernel(text=t + ["aenintr"]), [h])
        with self.assertRaisesRegex(kernel.KernelError, "aenintr"):
            kernel.check_base(base_kernel(data=["cdevsw", "io_init", "int2_tbl"]), [h])
        kernel.check_base(base_kernel(text=t + ["aenintr"],
                                      data=["cdevsw", "io_init", "int2_tbl"]), [h])
        with self.assertRaisesRegex(kernel.KernelError, "linked before"):
            kernel.check_base(base_kernel(text=t + [kernel.INT2_STUB]))
        kernel.check_result(elf(text_syms=("hydrainfo", "hydraintr", kernel.INT2_STUB)), [h])
        with self.assertRaisesRegex(kernel.KernelError, kernel.INT2_STUB):
            kernel.check_result(elf(text_syms=("hydrainfo", "hydraintr")), [h])

    def test_storage_kind(self):
        """z3660scsi: a controller of AMIX's dd/sd, no node of its own"""
        d = kernel.DRIVERS["z3660scsi"].with_info(
            {"id": "z3660scsi", "major": "", "bmajor": "18", "cmajor": "40", "line": "040",
             "init": "", "intr": "",
             "entries": "z3660queue z3660_scsicard z3660scsi_kvmap z3660scsi_kvunmap"})
        self.assertEqual((d.kind, d.node, d.major, d.bmajor, d.cmajor, d.init, d.intr),
                         ("storage", None, None, 18, 40, None, None))
        self.assertIn("dd/sd, b18/c40", kernel.describe(d))
        self.assertEqual(kernel.KIND_ORDER[0], "storage")
        # a Z3660 line kernel has it built in: refused, like any entry it has
        t = [s for s in BASE if s not in ("cdevsw", "io_init")] + ["cputype", "z3660queue"]
        with self.assertRaisesRegex(kernel.KernelError, "already has z3660queue"):
            kernel.check_base(base_kernel(text=t), [d])

    def test_stub(self):
        s = kernel.stub_source(["rtgfbinit", "hydrainit"])
        self.assertLess(s.index("jsr\tparinit"), s.index("jsr\trtgfbinit"))
        self.assertLess(s.index("jsr\trtgfbinit"), s.index("jsr\thydrainit"))
        self.assertIn(".globl\t%s" % kernel.STUB, s)
        self.assertLess(s.index("rts"), s.index(".align\t4"))


class ElfTools(unittest.TestCase):
    """amix-kernel-040 before amix-gate 6a47917 needs m68k-linux-gnu; m68k-elf
    alone is refused with a reason before anything runs."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.d = self.tmp.name
        self.bin = os.path.join(self.d, "bin")
        os.mkdir(self.bin)
        self.kit = os.path.join(self.d, "kit")
        os.mkdir(self.kit)
        self._dirs = kernel.ELF_DIRS
        kernel.ELF_DIRS = (self.bin,)

    def tearDown(self):
        kernel.ELF_DIRS = self._dirs
        self.tmp.cleanup()

    def tools(self, prefix):
        for t in ("as", "gcc", "nm"):
            p = os.path.join(self.bin, prefix + t)
            with open(p, "w") as f:
                f.write("#!/bin/sh\n")
            os.chmod(p, 0o755)

    def tool(self, text):
        with open(os.path.join(self.kit, kernel.K040_TOOL), "w") as f:
            f.write(text)

    def test_old_kit_needs_linux_gnu(self):
        self.tool("#!/bin/sh\nfor p in m68k-linux-gnu m68k-elf; do :; done\n")
        self.tools("m68k-elf-")
        self.assertIsNone(kernel.find_elf_tools(self.kit))
        self.assertIn("0.3 rev 1", kernel.elf_tools_missing(self.kit))
        self.tools("m68k-linux-gnu-")
        self.assertEqual(kernel.find_elf_tools(self.kit), self.bin)

    def test_rev1_takes_elf(self):
        self.tool("#!/bin/sh\n. \"$HERE/m68k-gas.sh\"\n")
        self.assertIn("developer/amix/gcc-14", kernel.elf_tools_missing(self.kit))
        self.tools("m68k-elf-")
        self.assertEqual(kernel.find_elf_tools(self.kit), self.bin)


class Relink(unittest.TestCase):
    """The order of the steps, with a stand-in as, ld and kit scripts that log."""

    def setUp(self):
        self.d = tempfile.mkdtemp()
        self.log = os.path.join(self.d, "calls")
        self.result = os.path.join(self.d, "result.o")
        self.ld = self.tool("ld", "echo ld >> %s\ncp %s \"$3\"\n" % (self.log, self.result))
        self.asm = self.tool("as", "echo as >> %s\ncp %s \"$2\"\n"
                             % (self.log, os.path.join(self.d, "as.in")))
        with open(os.path.join(self.d, "as.in"), "w") as f:
            f.write("stub")

    def tool(self, name, body):
        p = os.path.join(self.d, name)
        with open(p, "w") as f:
            f.write("#!/bin/sh\n" + body)
        os.chmod(p, stat.S_IRWXU)
        return p

    def kit(self, drv, files, info=None):
        k = os.path.join(self.d, drv)
        os.mkdir(k)
        names = list(files) + (["KIT.info"] if info is not None else [])
        for name in files:
            with open(os.path.join(k, name), "w") as f:
                if name.endswith(".py"):
                    f.write("import sys\nopen(%r, 'a').write(%r + ' ' + ' '.join(sys.argv[2:]) "
                            "+ '\\n')\n" % (self.log, name))
                else:
                    f.write(drv + name)
        if info is not None:
            with open(os.path.join(k, "KIT.info"), "w") as f:
                f.write(info)
        with open(os.path.join(k, "KIT.sha256"), "w") as f:
            for name in names:
                with open(os.path.join(k, name), "rb") as g:
                    f.write("%s  %s\n" % (hashlib.sha256(g.read()).hexdigest(), name))
        return k

    def result_has(self, syms):
        with open(self.result, "wb") as f:
            f.write(elf(text_syms=syms))

    def calls(self):
        with open(self.log) as f:
            return [line.strip() for line in f]

    def tearDown(self):
        shutil.rmtree(self.d)

    def test_old_kit_no_boot_routine(self):
        """rtgfb-kit 0.1: no KIT.info, no stub, no io_init retarget."""
        k = self.kit("rtgfb", ["rtgfb_030.o", "rtgfb_pad.o", "patch_rtgfb_cdevsw.py",
                               "check_relink_relocs.py"])
        self.result_has(RTGFB)
        out = os.path.join(self.d, "unix.rtgfb")
        kernel.relink(base_kernel(), out, ["rtgfb"], {"rtgfb": k}, self.ld, asm=self.asm)
        self.assertEqual(self.calls(), ["ld", "patch_rtgfb_cdevsw.py", "check_relink_relocs.py"])
        self.assertTrue(os.path.isfile(out))

    def test_two_drivers_one_stub(self):
        g = self.kit("rtgfb", ["rtgfb_030.o", "patch_rtgfb_cdevsw.py", "patch_io_init.py",
                               "check_relink_relocs.py"],
                     "id=rtgfb\nmajor=54\nnode=/dev/rtgfb\nline=030\ninit=rtgfbinit\n"
                     "entries=%s\nstreams=no\n" % " ".join(RTGFB))
        n = self.kit("hydra", ["hydra_030.o", "patch_hydra_cdevsw.py", "patch_io_init.py",
                               "check_relink_relocs.py"],
                     "id=hydra\nmajor=47\nnode=/dev/hya0\nline=030\ninit=hydrainit\n"
                     "entries=hydrainfo\nstreams=yes\n")
        self.result_has(RTGFB + ("rtgfbinit", "hydrainfo", "hydrainit", kernel.STUB))
        out = os.path.join(self.d, "unix.rtgfb+hydra")
        # given network first: the stub still calls graphics first
        kernel.relink(base_kernel(), out, ["hydra", "rtgfb"], {"rtgfb": g, "hydra": n}, self.ld,
                      asm=self.asm)
        calls = self.calls()
        self.assertEqual(calls[:2], ["as", "ld"])
        self.assertEqual(calls.count("patch_io_init.py %s" % kernel.STUB), 1)
        self.assertLess(calls.index("patch_hydra_cdevsw.py"),
                        calls.index("patch_io_init.py %s" % kernel.STUB))
        self.assertEqual(calls[-1], "check_relink_relocs.py")
        self.assertEqual(kernel.stub_source(["rtgfbinit", "hydrainit"]).count("jsr"), 3)

    def test_int2_chain_order(self):
        """kit patches, then patch_int2.py once, then patch_io_init.py once"""
        n = self.kit("hydra", ["hydra_030.o", "patch_hydra_cdevsw.py", "patch_int2.py",
                               "patch_io_init.py", "check_relink_relocs.py"],
                     "id=hydra\nmajor=47\nnode=/dev/hya0\nline=030\ninit=hydrainit\n"
                     "intr=hydraintr\nentries=hydrainfo hydrainit hydraintr\nstreams=yes\n")
        self.result_has(("hydrainfo", "hydrainit", "hydraintr", kernel.STUB, kernel.INT2_STUB))
        t = [x for x in BASE if x not in ("cdevsw", "io_init")] + ["aenintr"]
        kernel.relink(base_kernel(text=t, data=["cdevsw", "io_init", "int2_tbl"]),
                      os.path.join(self.d, "u"), ["hydra"], {"hydra": n}, self.ld, asm=self.asm)
        calls = self.calls()
        self.assertEqual(calls[:3], ["as", "as", "ld"])
        self.assertEqual(calls[3:6], ["patch_hydra_cdevsw.py",
                                      "patch_int2.py %s" % kernel.INT2_STUB,
                                      "patch_io_init.py %s" % kernel.STUB])
        self.assertEqual(calls[-1], "check_relink_relocs.py")

    def test_missing_kit_file(self):
        k = self.kit("rtgfb", ["rtgfb_030.o", "check_relink_relocs.py"])
        os.remove(os.path.join(k, "rtgfb_030.o"))
        with self.assertRaisesRegex(kernel.KernelError, "lacks rtgfb_030.o"):
            kernel.relink(base_kernel(), os.path.join(self.d, "u"), ["rtgfb"], {"rtgfb": k},
                          self.ld)

    def test_no_kit_for_the_line(self):
        """Z3660 Ethernet exists for the 040 line only: say so, not "not installed"."""
        with self.assertRaisesRegex(kernel.KernelError, "built for the 68040/060 port kernel only"):
            kernel.relink(base_kernel(), os.path.join(self.d, "u"), ["z3660net"], ld=self.ld)

    def provides_kit(self, name, objs, provides):
        """a kit whose objects are real ELF files: {file: (text globals, data size)}"""
        k = os.path.join(self.d, name)
        os.mkdir(k)
        names = []
        for fn, (syms, data) in objs.items():
            with open(os.path.join(k, fn), "wb") as f:
                f.write(elf(text_syms=syms, data=data))
            names.append(fn)
        with open(os.path.join(k, "KIT.info"), "w") as f:
            f.write("id=%s\nline=040\nprovides=%s\n" % (name, " ".join(provides)))
        names.append("KIT.info")
        with open(os.path.join(k, "KIT.sha256"), "w") as f:
            for fn in names:
                with open(os.path.join(k, fn), "rb") as g:
                    f.write("%s  %s\n" % (hashlib.sha256(g.read()).hexdigest(), fn))
        return k

    def test_provides(self):
        """an object of provides= globals the kernel has already is left out"""
        kv = (("dev_kvmap", "dev_kvunmap"), 0)
        a = self.provides_kit("va2000", {"va_040.o": (("va2000open",), 16), "kv.o": kv},
                              ["dev_kvmap", "dev_kvunmap"])
        b = self.provides_kit("xsurf100", {"xs_040.o": (("xsurf100info",), 16), "kv.o": kv},
                              ["dev_kvmap", "dev_kvunmap"])
        drvs = [kernel.DRIVERS["va2000"].with_info(kernel.kit_info(a)),
                kernel.DRIVERS["xsurf100"].with_info(kernel.kit_info(b))]
        listing = {"va2000": ["va_040.o", "kv.o"], "xsurf100": ["xs_040.o", "kv.o"]}
        kits = {"va2000": a, "xsurf100": b}
        t = [x for x in BASE if x not in ("cdevsw", "io_init")] + ["cputype"]
        # the base has dev_kvmap: both copies go
        objs = kernel.kit_objects(base_kernel(text=t + ["dev_kvmap", "dev_kvunmap"]), drvs,
                                  kits, listing)
        self.assertEqual([os.path.basename(o) for o in objs], ["va_040.o", "xs_040.o"])
        # it has not: the first copy is linked, the second (identical) one left out
        objs = kernel.kit_objects(base_kernel(text=t), drvs, kits, listing)
        self.assertEqual([os.path.relpath(o, self.d) for o in objs],
                         ["va2000/va_040.o", "va2000/kv.o", "xsurf100/xs_040.o"])
        # a partial overlap fails
        with self.assertRaisesRegex(kernel.KernelError, "dev_kvmap defined already, "
                                                        "dev_kvunmap not"):
            kernel.kit_objects(base_kernel(text=t + ["dev_kvmap"]), drvs, kits, listing)
        # a different object for the same globals fails
        c = self.provides_kit("zz9000eth", {"kv.o": (("dev_kvmap", "dev_kvunmap"), 0),
                                            "pad.o": (("zz9000ethinfo",), 4)},
                              ["dev_kvmap", "dev_kvunmap"])
        with open(os.path.join(c, "kv.o"), "ab") as f:
            pass
        d2 = kernel.DRIVERS["zz9000eth"].with_info(kernel.kit_info(c))
        other = self.provides_kit("z3660net", {"kv.o": (("dev_kvmap", "dev_kvunmap"), 4)},
                                  ["dev_kvmap", "dev_kvunmap"])
        d3 = kernel.DRIVERS["z3660net"].with_info(kernel.kit_info(other))
        with self.assertRaisesRegex(kernel.KernelError, "different object"):
            kernel.kit_objects(base_kernel(text=t), [drvs[0], d3], {"va2000": a,
                               "z3660net": other}, {"va2000": ["va_040.o", "kv.o"],
                                                    "z3660net": ["kv.o"]})
        # an object with .data cannot be left out
        with self.assertRaisesRegex(kernel.KernelError, "has .data"):
            kernel.kit_objects(base_kernel(text=t + ["dev_kvmap", "dev_kvunmap"]), [d3],
                               {"z3660net": other}, {"z3660net": ["kv.o"]})
        # provides= symbols are checked: defined exactly once in the result
        with self.assertRaisesRegex(kernel.KernelError, "dev_kvmap: 0 definitions"):
            kernel.check_result(elf(text_syms=("va2000open",)), [drvs[0].with_info(
                {"entries": "va2000open", "provides": "dev_kvmap"})])
        self.assertTrue(d2.provides)

    def test_fetch_syssrc(self):
        """the first source that has the file, checked against the pin; a file
        that does not match is never kept"""
        good = os.path.join(self.d, "syssrc.tgz")
        with open(good, "wb") as f:
            f.write(b"netbsd source")
        pin = hashlib.sha256(b"netbsd source").hexdigest()
        env = os.environ.get("XDG_DATA_HOME")
        os.environ["XDG_DATA_HOME"] = os.path.join(self.d, "data")
        try:
            gone = "file://" + os.path.join(self.d, "moved-to-the-archive.tgz")
            p = kernel.fetch_syssrc(pin, urls=(gone, "file://" + good))
            self.assertEqual(p, kernel.syssrc_cache())
            with open(p, "rb") as f:
                self.assertEqual(f.read(), b"netbsd source")
            os.remove(p)
            with self.assertRaisesRegex(kernel.KernelError, "not the pinned"):
                kernel.fetch_syssrc("0" * 64, urls=("file://" + good,))
            self.assertFalse(os.path.exists(kernel.syssrc_cache()))
            self.assertFalse(os.path.exists(kernel.syssrc_cache() + ".part"))
        finally:
            if env is None:
                os.environ.pop("XDG_DATA_HOME", None)
            else:
                os.environ["XDG_DATA_HOME"] = env
        self.assertTrue(kernel.SYSSRC_URLS[0].startswith("http://archive.netbsd.org/"))

    def test_listed_twice(self):
        k = self.kit("rtgfb", ["rtgfb_030.o", "check_relink_relocs.py"])
        with open(os.path.join(k, "KIT.sha256")) as f:
            first = f.readline()
        with open(os.path.join(k, "KIT.sha256"), "a") as f:
            f.write(first)
        with self.assertRaisesRegex(kernel.KernelError, "rtgfb_030.o more than once"):
            kernel.check_kit(k, "rtgfb")
        # kit-tools: the same refusal before a shared patch script runs
        with self.assertRaisesRegex(kernel.KernelError, "more than once"):
            kernel.check_tools(os.path.join(k, "check_relink_relocs.py"))
        os.remove(os.path.join(k, "KIT.sha256"))
        kernel.check_tools(os.path.join(k, "check_relink_relocs.py"))   # no listing: taken as is

    def test_040_kit_refused(self):
        k = self.kit("va2000", ["va2000_040.o", "check_relink_relocs.py"],
                     "id=va2000\nmajor=68\nnode=/dev/va2000\nline=040\n")
        with self.assertRaisesRegex(kernel.KernelError, "built for the 68040/060 port kernel"):
            kernel.relink(base_kernel(), os.path.join(self.d, "u"), ["va2000"], {"va2000": k},
                          self.ld)

    def test_kit_by_line(self):
        """va2000 (030) and va2000-040 (040): the base kernel's line picks."""
        share = os.path.join(self.d, "share")
        os.mkdir(share)
        k30 = self.kit("va2000", ["va2000_030.o", "check_relink_relocs.py"],
                       "id=va2000\nline=030\nentries=va2000open\n")
        k40 = self.kit("va2000-040", ["va2000_040.o", "check_relink_relocs.py"],
                       "id=va2000\nline=040\nentries=va2000open dev_kvmap\n")
        old = kernel._share_dir
        kernel._share_dir = lambda: share
        env = dict(os.environ)
        try:
            for k in (k30, k40):
                shutil.move(k, share)
            os.environ.pop("AMIX_VA2000_KIT", None)
            os.environ.pop("AMIX_VA2000_040_KIT", None)
            home = os.path.expanduser("~/Sources/usr-amix/amix-gate")
            if os.path.isdir(home):
                os.environ["HOME"] = self.d          # no amix-gate checkout in the way
            self.assertEqual(kernel.find_kit("va2000"), os.path.join(share, "va2000"))
            self.assertEqual(kernel.find_kit("va2000", "040"), os.path.join(share, "va2000-040"))
            with self.assertRaises(kernel.KernelError):
                kernel.find_kit("va2000", "060")
            # a port kernel: the 040 kit is linked, not the 030 one
            t = [s for s in BASE if s not in ("cdevsw", "io_init")] + ["cputype"]
            self.result_has(("va2000open", "dev_kvmap"))
            kernel.relink(base_kernel(text=t), os.path.join(self.d, "u"), ["va2000"],
                          ld=self.ld)
            with open(self.log) as f:
                self.assertEqual(f.read().split(), ["ld", "check_relink_relocs.py"])
        finally:
            kernel._share_dir = old
            os.environ.clear()
            os.environ.update(env)


if __name__ == "__main__":
    unittest.main()
