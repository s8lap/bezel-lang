"""The master-plan measurement scripts under
docs/proposals/papers/master-plan/work/ have NO self-test (#7514).

Two of them were fixed in R37 and neither fix came with a guard, so the class
of defect went unseen:

  * #7398 -- fetch_issues.sh never invalidated its page cache, so a stale page
    under-reported the count AND ended the pagination early. The fix drops the
    state's old pages before the loop and stops on an EMPTY page, not on a
    short one. This test plants a stale page and a total that is an exact
    multiple of 100, so both halves of the fix are exercised.
  * #7401 -- sept_plan_outcome.py computed the repo root with one `..` short
    and raised FileNotFoundError on every run. This test runs it from its own
    directory against fixture data, so the path arithmetic is exercised.

The third guard: the outputs these scripts write must stay IGNORED, or a run
dirties the tree.
"""
import json
import sys
import os
import stat
import subprocess
import tempfile
import unittest

from orch_tools_support import SCRIPTS

REPO = SCRIPTS.parent
WORK = "docs/proposals/papers/master-plan/work"

# A fake `gh api repos/s8lap/bezel-lang/issues?...page=N`: the open state holds
# 200 issues -- an EXACT multiple of the page size, so a loop that stops on a
# short page would stop after page 2 and report 100.
FAKE_GH = r"""#!/usr/bin/env bash
# A fake `gh api <url>` for fetch_issues.sh. The url is the second argument.
url="${2:-}"
page="$(printf '%s' "$url" | sed -n 's/.*[?&]page=\([0-9]*\).*/\1/p')"
state="$(printf '%s' "$url" | sed -n 's/.*[?&]state=\([a-z]*\).*/\1/p')"
[ -n "${FAKE_GH_LOG:-}" ] && printf '%s %s\n' "$state" "$page" >> "$FAKE_GH_LOG"
n=0
case "$state:$page" in
  open:1) n=100 ;;
  open:2) n=100 ;;
  open:*) n=0 ;;
  *)     n=0 ;;
esac
printf '['
for i in $(seq 1 "$n"); do
  [ "$i" -gt 1 ] && printf ','
  # The numbers are unique across pages, as the real API's are.
  num=$(( (page - 1) * 100 + i ))
  printf '{"number":%d,"title":"issue %d","state":"%s","labels":[],' "$num" "$num" "$state"
  printf '"created_at":"2026-01-01T00:00:00Z","updated_at":"2026-01-02T00:00:00Z",'
  printf '"closed_at":null,"comments":0,"body":""}'
done
printf ']'
"""


def _fake_gh(tmp):
    """A directory holding a fake `gh`, and the file it logs its requests to."""
    bindir = os.path.join(tmp, "bin")
    os.makedirs(bindir, exist_ok=True)
    log = os.path.join(tmp, "gh.log")
    path = os.path.join(bindir, "gh")
    with open(path, "w") as f:
        f.write(FAKE_GH)
    os.chmod(path, os.stat(path).st_mode | stat.S_IEXEC | stat.S_IXGRP | stat.S_IXOTH)
    return bindir, log


class FetchIssuesTest(unittest.TestCase):
    """fetch_issues.sh: no stale page, and no early stop on an exact multiple."""

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="fetch-issues-")
        tmp = self._tmp.name
        self.work = os.path.join(tmp, "work")
        os.makedirs(self.work)
        # The script writes into ITS OWN directory, so it runs from a copy.
        src = os.path.join(REPO, WORK, "fetch_issues.sh")
        self.script = os.path.join(self.work, "fetch_issues.sh")
        with open(src) as f:
            with open(self.script, "w") as g:
                g.write(f.read())
        os.chmod(self.script, os.stat(self.script).st_mode | stat.S_IEXEC)
        self.bindir, self.log = _fake_gh(tmp)

    def tearDown(self):
        self._tmp.cleanup()

    def test_a_stale_page_is_dropped_and_an_exact_multiple_does_not_stop_early(self):
        pages = os.path.join(self.work, "data", "pages")
        os.makedirs(pages)
        # A STALE page from an earlier run: 30 issues, long gone.
        stale = [{"number": 9000 + i, "title": "stale", "state": "open", "labels": [],
                  "created_at": "2026-01-01T00:00:00Z", "updated_at": "2026-01-01T00:00:00Z",
                  "closed_at": None, "comments": 0, "body": ""} for i in range(30)]
        with open(os.path.join(pages, "open-1.json"), "w") as f:
            json.dump(stale, f)

        env = dict(os.environ)
        env["PATH"] = self.bindir + os.pathsep + env["PATH"]
        env["FAKE_GH_LOG"] = self.log
        r = subprocess.run(["bash", self.script, "open"], cwd=self.work, env=env,
                           capture_output=True, text=True, timeout=120)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)

        # The merged file holds the LIVE 200 issues -- the stale page is gone.
        merged = os.path.join(self.work, "data", "issues-open.jsonl")
        with open(merged) as f:
            rows = [json.loads(l) for l in f if l.strip()]
        self.assertEqual(len(rows), 200)
        self.assertEqual([r["number"] for r in rows], list(range(1, 201)))
        self.assertNotIn(9000, [r["number"] for r in rows])

        # The count the script prints equals the fake's total.
        self.assertIn("open 200", r.stderr)

        # The pagination did not stop at page 2, whose 100 items are a FULL
        # page: page 3 was asked for, and it came back empty.
        asked = [l.split() for l in open(self.log).read().splitlines() if l.strip()]
        self.assertIn(["open", "3"], asked)
        self.assertNotIn(["open", "4"], asked)

    def test_the_stale_page_is_replaced_not_merged(self):
        pages = os.path.join(self.work, "data", "pages")
        os.makedirs(pages)
        with open(os.path.join(pages, "open-1.json"), "w") as f:
            json.dump([{"number": 9001, "title": "stale", "state": "open", "labels": [],
                        "created_at": "2026-01-01T00:00:00Z",
                        "updated_at": "2026-01-01T00:00:00Z", "closed_at": None,
                        "comments": 0, "body": ""}], f)
        env = dict(os.environ)
        env["PATH"] = self.bindir + os.pathsep + env["PATH"]
        env["FAKE_GH_LOG"] = self.log
        r = subprocess.run(["bash", self.script, "open"], cwd=self.work, env=env,
                           capture_output=True, text=True, timeout=120)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        with open(os.path.join(pages, "open-1.json")) as f:
            page1 = json.load(f)
        self.assertEqual(len(page1), 100)
        self.assertEqual(page1[0]["number"], 1)


class SeptPlanOutcomeTest(unittest.TestCase):
    """sept_plan_outcome.py: the repo root is five levels up, not three."""

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="sept-plan-")
        tmp = self._tmp.name
        # The script derives the repo root from its OWN location, so the tree
        # it is copied into has to have the same shape.
        papers = os.path.join(tmp, "docs", "proposals", "papers")
        work = os.path.join(papers, "master-plan", "work")
        os.makedirs(work)
        self.work = work
        src = os.path.join(REPO, WORK, "sept_plan_outcome.py")
        self.script = os.path.join(work, "sept_plan_outcome.py")
        with open(src) as f:
            with open(self.script, "w") as g:
                g.write(f.read())
        os.chmod(self.script, os.stat(self.script).st_mode | stat.S_IEXEC)
        # The fixture campaign document, in the place the script looks for it.
        with open(os.path.join(papers, "defect-campaign-2026-09.md"), "w") as f:
            f.write("# 2026-09 defect campaign\n\n"
                    "### Family A (fixture)\n\n"
                    "**Open members**: #1001 #1002\n\n"
                    "### Family B (fixture)\n\n"
                    "**Open members**: #1003\n")
        # The fixture tracker data.
        data = os.path.join(work, "data")
        os.makedirs(data)
        self._jsonl(os.path.join(data, "issues-open.jsonl"),
                    [{"number": 1001, "state": "open", "state_reason": None,
                      "closed_at": None, "title": "open one"},
                     {"number": 1003, "state": "open", "state_reason": None,
                      "closed_at": None, "title": "open three"}])
        self._jsonl(os.path.join(data, "issues-closed.jsonl"),
                    [{"number": 1002, "state": "closed", "state_reason": "completed",
                      "closed_at": "2026-02-01T00:00:00Z", "title": "closed two"}])

    def tearDown(self):
        self._tmp.cleanup()

    def _jsonl(self, path, rows):
        with open(path, "w") as f:
            for r in rows:
                f.write(json.dumps(r) + "\n")

    def test_it_runs_from_its_own_directory(self):
        r = subprocess.run([sys.executable, "-I", self.script], cwd=self.work,
                           capture_output=True, text=True, timeout=60)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("Family A", r.stdout)
        # #1001 and #1003 are open, #1002 is closed.
        self.assertIn("#1001", r.stdout)
        self.assertIn("#1003", r.stdout)

    def test_it_finds_the_campaign_document_at_the_repo_root(self):
        # The document is read from <repo root>/docs/proposals/papers/. If the
        # path arithmetic loses a level, the script dies with FileNotFoundError.
        r = subprocess.run([sys.executable, "-I", self.script], cwd=self.work,
                           capture_output=True, text=True, timeout=60)
        self.assertNotIn("FileNotFoundError", r.stdout + r.stderr)
        self.assertNotIn("FileNotFoundError", r.stderr)


class IgnoredOutputsTest(unittest.TestCase):
    """The measurement scripts' outputs stay ignored, or a run dirties the tree."""

    def _ignored(self, rel):
        r = subprocess.run(["git", "-C", str(REPO), "check-ignore", "-v", "--", rel],
                           capture_output=True, text=True, timeout=60)
        return r.returncode, r.stdout.strip()

    def test_the_clusters_tsv_is_ignored(self):
        rc, out = self._ignored(os.path.join(WORK, "out", "clusters.tsv"))
        self.assertEqual(rc, 0, out)
        self.assertIn("out/clusters.tsv", out)

    def test_the_fetched_tracker_data_is_ignored(self):
        rc, out = self._ignored(os.path.join(WORK, "data", "issues-open.jsonl"))
        self.assertEqual(rc, 0, out)
        self.assertIn("data/", out)


if __name__ == "__main__":
    unittest.main()
