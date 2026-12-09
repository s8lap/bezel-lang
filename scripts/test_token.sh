#!/usr/bin/env bash
# test_token.sh — hold ONE machine-wide TEST SLOT for the lifetime of a test
# process. Spawned by tests/test_main.cpp (holdTestToken) from every
# bezel_tests_<area> binary, sharded or not, before its first test runs.
#
# WHY A TEST RUN IS RATIONED AT ALL. MEASURED 2026-11-04 ~19:30:
# `build_jobserver.py status` read `available=20 held=0` (the box "idle")
# while ~20 whole-area bezel_tests_* processes ran across 17 lane worktrees
# (load 13). The pool rationed only compiles and links, so test runs were
# neither counted nor capped. Lanes start tests through dev_heavy.sh, through
# agent_check.sh, and by running build/tests/bezel_tests_<area> directly, so
# (as build_token.sh's header records for compiles) only a hook in the binary
# itself cannot be bypassed.
#
# WHY A POOL OF ITS OWN (#9595). Until 2026-11-27 this script took a token
# from the compiles' FIFO through build_token.sh. MEASURED 2026-11-27
# 15:56-18:10 NZDT: `available=0 held=20 tok_held=0 builds=37 tests=28
# tests_holding=0 tests_wait=28`, every test waiter queued ~50 min. The 37
# joined gmake were nine CMake build chains, each running ONE compile on its
# make's implicit slot (clang=10), so ~1 of the 20 checked-out tokens was in
# anybody's hand: ~19 were LOST (builds killed mid-flight never return
# theirs), and the daemon never re-mints a lost token while joined builds run
# (its "provable deficit" bound counts builds + build_jobs, which exceeds the
# pool whenever a few builds are up). Compiles still ran on their implicit
# slots; a test, which has no implicit slot, could not run at all. A scratch
# reproduction of the race the issue first suspected (37 joined makes with
# deep backlogs against 8 build_token.sh waiters on a 20-token FIFO) let every
# waiter through within ~12 s, so fairness on the FIFO was not the cause.
# Whatever happens to the compiles' pool, a test run must not depend on it:
# tests take one of BEZEL_TEST_SLOTS (default 6) slots of their own and never
# touch the FIFO.
#
# Protocol (the caller sets up the descriptors):
#   fd 0  the read end of a pipe whose write end ONLY the test process holds.
#         EOF on it means the test has exited, however it exited (SIGKILL too).
#   fd 3  the write end of a "ready" pipe. One byte is written to it once the
#         slot is in hand; EOF without a byte means no slot was taken.
#
# Cases:
#   1. BEZEL_TEST_TOKEN_HELD set -> answer at once and exit: this process
#      tree already holds a slot (test_main.cpp checks it too, first).
#   2. BEZEL_JOBSERVER=off (gate.sh) -> answer at once, take nothing.
#   3. Otherwise take a slot from $BEZEL_TEST_SLOTS_DIR (default
#      <BEZEL_JOBSERVER_DIR>/test-slots/), waiting in ARRIVAL ORDER.
#
# THE SLOTS are `slot.0` .. `slot.N-1`, each held by an exclusive flock(2)
# while a test runs. The kernel drops a flock however its holder dies, so a
# SIGKILLed holder can never leak a slot (the FIFO's failure mode) and no
# daemon or audit is involved.
#
# THE QUEUE is arrival-ordered by a chain of flocks (a CLH queue lock), not a
# polling race. flock(2) itself does not promise FIFO hand-off: a released
# lock wakes every blocked waiter and whichever is scheduled first wins, which
# is the same shape as the FIFO race. So instead, under a short mutex
# (`queue.lock`), an arriving waiter reads `tail` (the newest waiter's name),
# creates and locks its own `queue/q.<time>.<pid>`, records its predecessor's
# name in it and becomes the new `tail`. It then blocks on its PREDECESSOR's
# file alone, so each release wakes exactly one waiter. Only the head of the
# queue (no live predecessor) looks for a free slot. Once it has one it marks
# its file granted (a `+` line), removes it and drops its lock, which makes its
# successor the head. A waiter that dies leaves its file unmarked; its
# successor reads the dead waiter's predecessor from it and waits on that one
# instead, so a crash costs no place in the order. Names carry the time as
# well as the pid, so a reused pid never names a live waiter's file.
# A queued waiter whose test has already exited (fd 0 at EOF) leaves the
# queue instead of waiting for a slot it would give straight back.
#
# The holder's comm is `bzl-test-wait` while queued and `bzl-test-held` while
# it holds a slot, NOT `bzl-tok-*`: the jobserver daemon counts `bzl-tok-held`
# FIFO holders as holding a FIFO token, and these never hold one.
# `build_jobserver.py status` reports this pool as `test_slots= test_held=
# test_wait=`.
#
# The holder is a CHILD of the test, not a wrapper around it: the test keeps
# its own pid, so `kill <pid>` / timeout(1) still reach the test itself.
set -u
# Already held for this process tree (test_main.cpp sets it once its slot is
# in hand): a test binary started by a test must not queue for a second slot
# while its parent holds the first. test_main.cpp checks this too, before it
# spawns anything; this copy is what the script self-tests can reach.
if [ -n "${BEZEL_TEST_TOKEN_HELD:-}" ]; then
  printf T >&3
  exit 0
fi

# Answer the test, then hold until it exits (EOF on fd 0). Every lock this
# process holds is released by the kernel when it exits.
_hold() {
  printf T >&3
  exec 3>&-
  while IFS= read -r -d '' _; do :; done
  exit 0
}

[ "${BEZEL_JOBSERVER:-on}" = off ] && _hold

_set_comm() { printf '%s' "$1" > "/proc/$BASHPID/comm" 2>/dev/null || true; }
_fail() {
  echo "test_token.sh: $1; running the test without a slot" >&2
  exit 75
}
# The test is gone (EOF on fd 0; the test never writes to it).
_test_gone() { read -r -t 0 -u 0; }

_js="${BEZEL_JOBSERVER_DIR:-/var/tmp/bezel-scratch/jobserver}"
_sdir="${BEZEL_TEST_SLOTS_DIR:-$_js/test-slots}"
# The pool size: BEZEL_TEST_SLOTS, else the machine-wide `size` file in the
# slots dir (one line, a positive integer; the operator's durable knob, read
# by build_jobserver.py status too), else 6. A file, not only the variable,
# because a lane's environment is fixed at dispatch and every worktree runs
# its own copy of this script: the file retunes the pool for all of them.
_n="${BEZEL_TEST_SLOTS:-}"
[ -n "$_n" ] || { read -r _n < "$_sdir/size"; } 2>/dev/null || _n=""
case "$_n" in ''|*[!0-9]*|0) _n=6 ;; esac
_q="$_sdir/queue"
[ -d "$_q" ] || mkdir -p "$_q" 2>/dev/null
_set_comm bzl-test-wait

# Join the queue (under the mutex, held for a few file operations).
exec {_mx}>>"$_sdir/queue.lock" || _fail "cannot open $_sdir/queue.lock"
flock "$_mx" || _fail "cannot lock $_sdir/queue.lock"
_me="q.${EPOCHREALTIME/[.,]/}.$BASHPID"
_pred=
{ IFS= read -r _pred < "$_sdir/tail"; } 2>/dev/null
_pfd=
# Opened INSIDE the mutex, so a prune (also under it) cannot remove the
# predecessor's file first. A file that is gone was granted and removed.
[ -n "$_pred" ] && { exec {_pfd}<"$_q/$_pred"; } 2>/dev/null
exec {_qfd}>"$_q/$_me" || _fail "cannot create $_q/$_me"
flock -n "$_qfd" || _fail "cannot lock $_q/$_me"
if [ -n "$_pfd" ]; then printf '%s\n' "$_pred" >&"$_qfd"; else printf '\n' >&"$_qfd"; fi
printf '%s\n' "$_me" > "$_sdir/tail" || _fail "cannot write $_sdir/tail"
# Prune the files of waiters that died queued, long after any successor has
# walked past them (a live waiter's file is locked, so flock -n fails on it).
while IFS= read -r -d '' _f; do
  { exec {_x}<"$_f"; } 2>/dev/null || continue
  flock -n "$_x" && rm -f -- "$_f"
  exec {_x}<&-
done < <(find "$_q" -maxdepth 1 -name 'q.*' -mmin +1440 -print0 2>/dev/null)
exec {_mx}>&-

# Wait behind the predecessor. Bounded flock waits, so a test that exits
# while queued is noticed.
while [ -n "$_pfd" ]; do
  if flock -s -w 2 "$_pfd" {_qfd}>&-; then
    _up= _mark=
    { IFS= read -r _up; IFS= read -r _mark; } <&"$_pfd"
    exec {_pfd}<&-
    _pfd=
    # Granted -> this waiter is the head. Died queued -> wait on ITS
    # predecessor, opened under the mutex like the first one.
    if [ "$_mark" != + ] && [ -n "$_up" ]; then
      exec {_mx}>>"$_sdir/queue.lock" && flock "$_mx" {_qfd}>&-
      { exec {_pfd}<"$_q/$_up"; } 2>/dev/null || _pfd=
      exec {_mx}>&-
    fi
  elif _test_gone; then
    rm -f -- "$_q/$_me"
    exit 0
  fi
done

# The head: take the first free slot.
_lfd=
_k=0
while [ -z "$_lfd" ]; do
  _opened=0
  for (( _i = 0; _i < _n; _i++ )); do
    exec {_try}>>"$_sdir/slot.$_i" || continue
    _opened=1
    if flock -n "$_try"; then
      _lfd=$_try
      break
    fi
    exec {_try}>&-
  done
  [ -n "$_lfd" ] && break
  # The slot dir is unusable (disk full, permissions): say so and let the
  # test run, as test_main.cpp does when no slot is taken.
  [ "$_opened" = 1 ] || _fail "cannot open a slot in $_sdir"
  _test_gone && { rm -f -- "$_q/$_me"; exit 0; }
  # All N busy: a bounded wait on one of them, then look at all of them again.
  _s=$_k
  _k=$(( (_k + 1) % _n ))
  exec {_try}>>"$_sdir/slot.$_s" || continue
  if flock -w 1 "$_try" {_qfd}>&-; then
    _lfd=$_try
  else
    exec {_try}>&-
  fi
done

# Granted: mark it for the successor, leave the queue, hold the slot.
printf '+\n' >&"$_qfd"
rm -f -- "$_q/$_me"
exec {_qfd}>&-
_set_comm bzl-test-held
_hold
