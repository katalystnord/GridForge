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


class SigningOrder(unittest.TestCase):
    def signed(self, names, app_form):
        """What is signed, in order, for a folder holding these programs."""
        with tempfile.TemporaryDirectory() as tmp:
            app = os.path.realpath(os.path.join(tmp, "GridForge.app"))
            for n in names:
                path = os.path.join(app, *n.split("/"))
                os.makedirs(os.path.dirname(path), exist_ok=True)
                with open(path, "wb") as f:
                    f.write(MACHO)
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


if __name__ == "__main__":
    unittest.main()
