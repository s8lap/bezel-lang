"""#11331: the tidy tier's sanitizing filter must not remove the COMPILER.

THE DEFECT.  `scripts/check_tidy.sh` copies `compile_commands.json` through a
jq filter that removed the first token of every command whenever that token
CONTAINED "ccache".  On this machine the COMPILER ITSELF lives in the ccache
directory -- `/usr/lib64/ccache/clang++` -- so its path matches the pattern
and the filter removed the compiler from EVERY command.  MEASURED on this
tree: 6015 of 6015 entries started with `/usr/lib64/ccache/clang++`, and
after the old filter not ONE of them started with a program: the first word
was an ARGUMENT (`-DBEZELC_PATH=...`, `-I<tree>/src`).  A tool that reads
the database and takes the first word as the program to run therefore lost
the first define and the first include path of every file.

THE REPAIR.  The first token is removed only when the NEXT token is a
compiler too: `ccache clang++ ...` loses the launcher, and
`/usr/lib64/ccache/clang++ ...` keeps its compiler.

WHAT THIS MEASURES.  Two arms, both against the REAL script:

  * the script's OWN self-test mode (`scripts/check_tidy.sh --self-test`),
    which needs jq and nothing else; and
  * the REAL script over a synthetic build directory, with STUB
    `clang-tidy`/`run-clang-tidy` on PATH (so no analysis runs), reading the
    SANITIZED DATABASE the script actually wrote.

The second arm is the one that measures the defect: it reads the file the
script produced, not a re-implementation of the filter.
"""
import json
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parent
SCRIPTS = HERE.parent.parent
ROOT = SCRIPTS.parent
CHECK_TIDY = SCRIPTS / "check_tidy.sh"

# The two spellings of a ccache command, plus the two other shapes the
# filter has to keep handling.
LAUNCHER = "ccache clang++ -DFOO=1 -I/x -c launcher.cpp -o launcher.o"
COMPILER = "/usr/lib64/ccache/clang++ -DFOO=1 -I/x -c compiler.cpp -o compiler.o"
PLAIN = "/usr/bin/g++ -DFOO=1 -I/x -c plain.cpp -o plain.o"
NESTED = ("ccache /usr/lib64/ccache/clang++ -DFOO=1 -c nested.cpp "
          "-o nested.o")
COMPOUND = "/usr/bin/g++ -DFOO=1 -c drop.cpp -o drop.o && ar rcs d.a drop.o"
PCH = ("/usr/bin/g++ -DFOO=1 -Xclang -include -Xclang /pch.h -c pch.cpp "
       "-o pch.o")

DB = [
    {"file": "launcher.cpp", "command": LAUNCHER},
    {"file": "compiler.cpp", "command": COMPILER},
    {"file": "plain.cpp", "command": PLAIN},
    {"file": "nested.cpp", "command": NESTED},
    {"file": "drop.cpp", "command": COMPOUND},
    {"file": "pch.cpp", "command": PCH},
]


def _first_word(command):
    return command.split(" ", 1)[0]


class CheckTidyFilterTest(unittest.TestCase):
    """The filter, measured on the database the REAL script writes."""

    def _stubs(self, root):
        """A PATH with stub `clang-tidy`/`run-clang-tidy`; -> that PATH."""
        bindir = pathlib.Path(root) / "bin"
        bindir.mkdir(parents=True, exist_ok=True)
        for name in ("clang-tidy", "run-clang-tidy"):
            stub = bindir / name
            stub.write_text("#!/usr/bin/env bash\nexit 0\n")
            stub.chmod(0o755)
        return str(bindir) + os.pathsep + os.environ.get("PATH", "")

    def _sanitized(self):
        """-> the sanitized database the REAL script writes for DB."""
        tmp = tempfile.mkdtemp(prefix="tidy-filter-")
        self.addCleanup(shutil.rmtree, tmp, ignore_errors=True)
        build = pathlib.Path(tmp) / "build"
        build.mkdir()
        (build / "compile_commands.json").write_text(json.dumps(DB))
        env = dict(os.environ)
        env["PATH"] = self._stubs(tmp)
        proc = subprocess.run(["bash", str(CHECK_TIDY), str(build)],
                              cwd=str(ROOT), env=env, capture_output=True,
                              text=True, timeout=600)
        out = build / "tidy" / "compile_commands.json"
        self.assertTrue(out.is_file(),
                        "the script wrote no sanitized database (rc=%d):\n%s\n%s"
                        % (proc.returncode, proc.stdout, proc.stderr))
        return json.loads(out.read_text())

    def test_a_compiler_in_the_ccache_directory_is_kept(self):
        """THE DEFECT: the compiler was the token the filter removed."""
        cmds = {e["file"]: e["command"] for e in self._sanitized()}
        self.assertEqual(_first_word(cmds["compiler.cpp"]),
                         "/usr/lib64/ccache/clang++",
                         "the compiler was removed from the command: %r"
                         % cmds["compiler.cpp"])
        self.assertTrue(cmds["compiler.cpp"].startswith(
            "/usr/lib64/ccache/clang++ "),
            "the command must still START with its compiler: %r"
            % cmds["compiler.cpp"])

    def test_a_launcher_before_a_compiler_is_removed(self):
        """The control: the LAUNCHER is still removed -- that is the point
        of the filter, and the rule must not have been dropped with it."""
        cmds = {e["file"]: e["command"] for e in self._sanitized()}
        self.assertEqual(_first_word(cmds["launcher.cpp"]), "clang++",
                         "the launcher was not removed: %r" % cmds["launcher.cpp"])
        self.assertEqual(_first_word(cmds["nested.cpp"]),
                         "/usr/lib64/ccache/clang++",
                         "the launcher before the ccache compiler was not "
                         "removed: %r" % cmds["nested.cpp"])

    def test_the_other_two_caveats_still_hold(self):
        """The other two filters of the same program must survive the change.

        An entry whose command contains `&&` and an entry whose file ends
        `.o` are dropped, and the PCH arguments are removed.
        """
        cmds = {e["file"]: e["command"] for e in self._sanitized()}
        self.assertNotIn("drop.cpp", cmds,
                         "an entry whose command contains '&&' was kept")
        self.assertNotIn("-Xclang -include", cmds["pch.cpp"],
                         "the PCH arguments were kept: %r" % cmds["pch.cpp"])

    def test_the_scripts_own_self_test_agrees(self):
        """The script's own self-test mode: it must run and it must PASS.

        It is the mode a reader runs first, and it needs jq and nothing else.
        """
        r = subprocess.run(["bash", str(CHECK_TIDY), "--self-test"],
                           cwd=str(ROOT), capture_output=True, text=True,
                           timeout=600)
        self.assertEqual(r.returncode, 0,
                         "the self-test failed:\n%s\n%s" % (r.stdout, r.stderr))
        self.assertIn("check-tidy self-test: OK", r.stdout)
        self.assertIn("/usr/lib64/ccache/clang++", r.stdout,
                      "the self-test did not report the compiler it keeps: %r"
                      % r.stdout)


if __name__ == "__main__":
    unittest.main()
