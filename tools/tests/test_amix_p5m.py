#!/usr/bin/env python3
"""The require forms of a component manifest, as amix-p5m publishes them and
amix-requires reads them:
  require  comp                        depend fmri=comp
  require  comp >= 1.6                 depend fmri=comp@1.6
  require  comp >= 18.3.6 rev 22       depend fmri=comp@18.3.6,2.1-22
The last is a rebuild under the same version (x11/mesa-183's libzzgl for
demos/xmas 2); amix-pkg 0.5.9 compares the branch of such a minimum.
Run: python3 -I tools/tests/test_amix_p5m.py"""
import importlib.machinery
import importlib.util
import os
import tempfile
import unittest

TOOLS = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def load(name):
    loader = importlib.machinery.SourceFileLoader(name.replace("-", "_"), os.path.join(TOOLS, name))
    spec = importlib.util.spec_from_loader(loader.name, loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod


p5m = load("amix-p5m")
requires = load("amix-requires")

MANIFEST = """name     demos/example
version  2
require  x11/x11r6.3
require  system/z3660-core-amix >= 1.6
require  x11/mesa-183 >= 18.3.6 rev 22
"""


class RequireForms(unittest.TestCase):
    def manifest(self, text):
        fd, path = tempfile.mkstemp(suffix=".manifest")
        with os.fdopen(fd, "w") as f:
            f.write(text)
        self.addCleanup(os.unlink, path)
        return path

    def test_p5m_reads_three_forms(self):
        m = p5m.read_manifest(self.manifest(MANIFEST))
        self.assertEqual(m["require"], [("x11/x11r6.3", None, None),
                                        ("system/z3660-core-amix", "1.6", None),
                                        ("x11/mesa-183", "18.3.6", "22")])

    def test_p5m_fmri(self):
        self.assertEqual(p5m.require_fmri("x11/x11r6.3", None, None), "x11/x11r6.3")
        self.assertEqual(p5m.require_fmri("system/z3660-core-amix", "1.6", None),
                         "system/z3660-core-amix@1.6")
        self.assertEqual(p5m.require_fmri("x11/mesa-183", "18.3.6", "22"),
                         "x11/mesa-183@18.3.6,%s-22" % p5m.BUILD_RELEASE)
        self.assertEqual(p5m.require_fmri("desktop/cde", "2.2.4a", "3"), "desktop/cde@2.2.4.1,2.1-3")

    def test_p5m_refuses_bad_forms(self):
        for bad in ("require  x11/mesa-183 >= 18.3.6 rev\n", "require  x11/mesa-183 >= 18.3.6 rev x\n",
                    "require  x11/mesa-183 18.3.6\n", "require  x11/mesa-183 >= 18.3.6 build 2\n"):
            with self.assertRaises(SystemExit):
                p5m.read_manifest(self.manifest("name x/y\nversion 1\n" + bad))

    def test_requires_reads_rev(self):
        m = requires.read(self.manifest(MANIFEST))
        self.assertEqual(m["require"], ["x11/x11r6.3", "system/z3660-core-amix", "x11/mesa-183"])
        self.assertEqual(m["minver"], {"system/z3660-core-amix": "1.6", "x11/mesa-183": "18.3.6"})
        self.assertEqual(m["minrev"], {"x11/mesa-183": "22"})

    def test_requires_rev_only_for_require(self):
        with self.assertRaises(SystemExit):
            requires.read(self.manifest("name x/y\nversion 1\nbuild  library/lib060 >= 1 rev 2\n"))


if __name__ == "__main__":
    unittest.main()
