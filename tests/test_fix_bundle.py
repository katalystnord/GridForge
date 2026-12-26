#!/usr/bin/env python3
# The order tools/macos/fix-bundle.py signs GridForge.app in, checked
# without a Mac: codesign, asked to sign an app's main program, signs the
# app, and refuses while another program in it is unsigned. On Apple
# silicon the linker had signed them all; on an Intel Mac nothing had, and
# GridForge.app was not signed (macos-15-intel, 2026-12-23).
import importlib.util
import os
import plistlib
import sys
import tempfile
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("fix_bundle", os.path.join(HERE, "..", "tools", "macos", "fix-bundle.py"))
fix_bundle = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fix_bundle)

MACHO = bytes.fromhex("cffaedfe") + b"\0" * 28
UNIVERSAL = bytes.fromhex("cafebabe") + b"\0" * 28  # one file for several processors


class SigningOrder(unittest.TestCase):
    def signed(self, names, app_form, content=MACHO):
        """What is signed, in order, for a folder holding these programs."""
        with tempfile.TemporaryDirectory() as tmp:
            app = os.path.realpath(os.path.join(tmp, "GridForge.app"))
            for n in names:
                path = os.path.join(app, *n.split("/"))
                os.makedirs(os.path.dirname(path), exist_ok=True)
                with open(path, "wb") as f:
                    f.write(content)
            if app_form:
                with open(os.path.join(app, "Contents", "Info.plist"), "wb") as f:
                    plistlib.dump({"CFBundleExecutable": "GridForge"}, f)
            order = []

            def run(*args):
                if args[0] == "codesign" and "--sign" in args:
                    order.append(os.path.relpath(args[-1], app).replace(os.sep, "/"))
                return ""

            argv = ["fix-bundle.py", app] + ([] if app_form else [os.path.join(app, "lib")])
            with mock.patch.object(fix_bundle, "run", run), mock.patch.object(fix_bundle, "tool", lambda *a: None), \
                    mock.patch.object(sys, "argv", argv):
                self.assertEqual(fix_bundle.main(), 0)
            return order

    def test_the_main_program_is_signed_with_the_app_after_everything_else(self):
        others = ["Contents/MacOS/gf-study", "Contents/Frameworks/libz.1.dylib",
                  "Contents/lib/gridforge/toolkits/calculix/ccx"]
        order = self.signed(["Contents/MacOS/GridForge"] + others, True)
        self.assertEqual(order[-1], ".")  # the app, and so its main program
        self.assertNotIn("Contents/MacOS/GridForge", order)
        self.assertEqual(sorted(order[:-1]), sorted(others))

    def test_a_folder_that_is_no_app_has_every_file_signed(self):
        self.assertEqual(sorted(self.signed(["bin/ccx", "lib/libomp.dylib"], False)), ["bin/ccx", "lib/libomp.dylib"])

    # conda-forge's libgcc_s.1.1.dylib for Intel was left unsigned, and the
    # app with it (macos-15-intel, 2026-12-23).
    def test_a_library_for_several_processors_is_signed_too(self):
        self.assertEqual(self.signed(["lib/libgcc_s.1.1.dylib"], False, UNIVERSAL), ["lib/libgcc_s.1.1.dylib"])

    # otool lists such a file's commands once for each processor, and
    # install_name_tool changes all of them at once: a second removal of the
    # same rpath fails.
    def test_its_rpath_is_removed_once(self):
        listing = "cmd LC_RPATH\n  cmdsize 32\n  path /build/lib (offset 12)\n" * 2
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "libboth.dylib")
            with mock.patch.object(fix_bundle, "run", lambda *a: listing):
                for content, times in ((UNIVERSAL, 1), (MACHO, 2)):
                    with open(path, "wb") as f:
                        f.write(content)
                    self.assertEqual(fix_bundle.load_commands(path)[0], ["/build/lib"] * times)


if __name__ == "__main__":
    unittest.main()
