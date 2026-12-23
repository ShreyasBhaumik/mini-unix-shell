import os
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BINARY = ROOT / "msh"


class MiniShellTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        subprocess.run(["make", "clean"], cwd=ROOT, check=True,
                       stdout=subprocess.DEVNULL)
        subprocess.run(["make"], cwd=ROOT, check=True)

    def run_shell(self, commands, cwd=None):
        return subprocess.run(
            [str(BINARY)],
            input=commands,
            text=True,
            capture_output=True,
            cwd=cwd,
            timeout=5,
        )

    def test_external_command(self):
        result = self.run_shell("printf hello\n")
        self.assertEqual(result.stdout, "hello")

    def test_pipeline(self):
        result = self.run_shell("printf 'hello\\n' | tr a-z A-Z\n")
        self.assertEqual(result.stdout, "HELLO\n")

    def test_pwd_builtin(self):
        result = self.run_shell("pwd\n")
        self.assertIn(str(ROOT), result.stdout)

    def test_output_redirection(self):
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / "result.txt"
            result = self.run_shell(f"printf hello > {output}\n")
            self.assertEqual(result.returncode, 0)
            self.assertEqual(output.read_text(), "hello")

    def test_input_redirection(self):
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / "input.txt"
            source.write_text("from-file")
            result = self.run_shell(f"cat < {source}\n")
            self.assertEqual(result.stdout, "from-file")

    def test_cd_changes_shell_directory(self):
        with tempfile.TemporaryDirectory() as directory:
            result = self.run_shell(f"cd {directory}\npwd\n", cwd=ROOT)
            self.assertIn(directory, result.stdout)


if __name__ == "__main__":
    unittest.main()
