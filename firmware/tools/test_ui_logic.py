"""Compiles and runs the touch screens' logic on this computer. Needs g++."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent


class UiLogicTests(unittest.TestCase):
    @unittest.skipUnless(shutil.which("g++"), "g++ is not installed")
    def test_logic(self):
        with tempfile.TemporaryDirectory() as folder:
            program = Path(folder) / "test"
            build = subprocess.run(
                ["g++", "-std=c++11", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", "-I", HERE.parent / "include",
                 HERE / "test_ui_logic.cpp", "-o", program], capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stderr)
            run = subprocess.run([program], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stderr)


if __name__ == "__main__":
    unittest.main()
