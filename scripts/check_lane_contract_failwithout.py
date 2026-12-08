#!/usr/bin/env python3
"""A SEMANTIC claim checker for `docs/ops/lane-contract.md` item 7's fail-without leg.

WHY THIS EXISTS (#10331).  Item 7 is the PRODUCER's fail-without procedure and
it is PROSE, so a prose change cannot turn a gtest row red.  This probe does
the next best thing: it MEASURES what item 7's procedure DOES, on a synthetic
repository, and compares the measurement with what item 7 CLAIMS.  The
precedents are `scripts/check_review_contract_failwithout.py` (the
reviewer-side twin, #10405) and `scripts/check_review_base_leg_claims.py`.

WHAT IS MEASURED.  Two things, and both are executions, not phrase greps.

  M1  THE SPELLING ITEM 7 TEACHES.  Item 7's own backticked revert spelling is
      run on a synthetic repository whose fix MODIFIES `src/a.cpp` and ADDS the
      new row's test file `tests/new_row.cpp`.  The leg it produces is
      CERTIFIED only when it really is the base leg: the revert landed (the
      status is non-empty and the index's tree differs from the tip's tree), the
      fix's change is gone (`src/a.cpp` holds the base's content), and the
      paths that differ from the base are EXACTLY the test files that carry the
      new row, AND those files are the FIX's own copy.  A spelling that does
      not certify does not produce a proof.

      The spelling MEASURED is the DOCUMENT'S OWN template, with its
      placeholders substituted.  That is the defect #10412 measured in the
      reviewer-side instrument: it classified a taught spelling into a shape by
      prefix match and then measured a CANONICAL REPRESENTATIVE of that shape,
      so a document teaching `git revert -n --no-edit <base>` -- the wrong leg
      -- was measured with `git revert -n --no-edit <the fix's sha>` and
      passed.  Here the document's own text is what runs.

      The classifier is a SHAPE test, not an enumeration (#10415): ANY
      `git revert ...` that is not a session-control verb is a base-leg
      spelling, whatever the flags are (`-n`, `--no-commit`, `--no-edit`), and
      a `git -c <key>=<value>` prefix does not change what a revert does.  A
      spelling that names a ref IN FULL (`HEAD~1`) is measured too.

  M1b EVERY COMMAND ITEM 7 TEACHES.  A taught command that UNDOES the leg --
      it puts the fix's change back, or the tip's tree back -- makes the leg
      read as MEASURED when it is not.  Each such command is MEASURED: it is
      run ON TOP OF the leg item 7 teaches, and the leg is measured again.  A
      command that leaves the leg certified is not a destroyer.  A destroyer
      taught BEFORE the row runs is a FINDING; taught AFTER it, it is the
      restore step the document really teaches.  "Before the row" is decided
      by the document's OWN order, against the vocabulary of `_ROW_RUN_CUE`;
      a document that does not say where the row runs is treated as teaching
      the destroyer BEFORE the row (fail closed).

      ⚠ AND THE MEASUREMENT IS NOT AN EXCURSION FOR EVERY COMMAND (#10420):
      a taught command that CANNOT BE RUN is a FINDING, never a silent skip.
      Two shapes cannot be run: a command whose path or ref placeholder this
      checker does not know (it is not substituted, so it is not run, so it
      cannot be shown to be harmless), and a command that carries a git(1)
      global option that RELOCATES the repository or that makes a PROGRAM
      run (this checker REFUSES to run it -- see THE SANDBOX below).  Both
      are findings, because a taught command that has not been shown to be
      harmless has not been shown to be harmless.

  M2  THE FACTS ITEM 7 REQUIRES.  A leg is only a proof if the conditions item
      7 states REJECT the legs that are not proofs.  Four such legs are built
      and the document's own certification commands are EXECUTED in each:

        S1  a stray UNSTAGED edit to a path the fix did not touch.  `git
            write-tree` writes the INDEX, so the edit is invisible to it, and
            the path-scoped check does not name that path, so the leg reads as
            MEASURED while the build reads a tree that is not the base's.
        S2  an UNTRACKED file.  It is in neither the index nor `git diff`, so
            every index-side check passes, and the sweep's own walk of the
            filesystem reads it.
        S3  a revert that removed MORE than the fix (the wrong leg).  The
            fix's own path holds the base's content, so item 7's path-scoped
            check passes, yet the base's own path holds a THIRD version.
        S4  the row's TEST FILE rewritten, so the row goes red for the WRONG
            reason.  The PATH is the row's own, so every path-SET condition
            still holds; only the CONTENT is wrong.

      A condition is ARMED when item 7 teaches the command that implements it,
      and it FIRES when that command, run in the state, rejects it.  A state
      that no armed condition rejects is a FINDING: the leg would read as
      measured and is not.  The finding quotes what the commands item 7 DOES
      teach read in that state, so the finding is a measurement and not an
      assertion about the prose.

  THE SUBSTITUTE FOR THE LITERAL LANDING RULE.  The literal rule -- the
      index's tree must be the base's tree -- is unreachable producer-side,
      because item 7 requires the new row's test file to SURVIVE the revert,
      so the tree legitimately differs from the base's on that path (#10331).
      The substitute is: the paths that differ from the base are EXACTLY the
      row's test files, AND those files are the FIX's own copy.  It therefore
      tolerates the row's test files' PRESENCE and nothing else; the literal
      tolerated no difference at all (#10415).

SCOPE (stated, not hidden).  The synthetic fix MODIFIES a source file and
ADDS the new row's test file.  The HALF-REVERT shape -- a fix that adds a
SOURCE file, which a directory pathspec (`git checkout <base> -- src/`) leaves
behind -- is NOT modelled, and neither is a procedure that restores DELETED
files.  A spelling that needs completing steps item 7 states in prose is
therefore measured only as far as the spelling itself goes.  The HALF-REVERT
shape is the ONE shape #10415's arms leave ACCEPTED, and it is left ACCEPTED
on purpose: modelling it would make the shipped item 7's own alternative
(`git checkout <base> -- <the files the fix MODIFIED>`) a half-revert too,
and that would turn the shipped document RED.  The ORDER in which item 7's
commands run is decided by the document's own text and the vocabulary of
`_ROW_RUN_CUE`; a document that words the row-run differently is treated as
fail-closed.

  THE SANDBOX, AND WHY A TAUGHT COMMAND IS REFUSED BEFORE IT RUNS (#10420).
      The checker EXECUTES the document's own commands, so the synthetic
      repository has to be a sandbox.  It is not one: git's rule is that the
      LAST location option wins, and the checker runs `git -C <synthetic>
      ...`, so a taught command that carries a repository-location option
      RELOCATES the command OUT of the sandbox, with the caller's
      privileges.  MEASURED: a document teaching `git -C <absolute path>
      reset --hard HEAD~1` moved the HEAD of an unrelated repository back one
      commit, and the checker reported ACCEPT.

      So a taught command that carries a git(1) GLOBAL OPTION that RELOCATES
      the repository, or that makes a PROGRAM run, is REFUSED, and refused
      BEFORE it runs.  The set of options is READ FROM git(1) ITSELF
      (`git help git`, its OPTIONS section), NOT written out here: a
      hand-written list is always behind the manual, and #10418 measured four
      global options (`--literal-pathspecs`, `--glob-pathspecs`,
      `--noglob-pathspecs`, `--icase-pathspecs`) that a hand-written list had
      omitted.  What each option DOES is MEASURED against git itself on a
      throwaway repository -- the repository git then acts on is read back,
      and a program planted for the probe is watched for -- so the refused
      set is what RELOCATES or what makes a program run, not a guess and not
      an allowlist.

      WHAT IS REFUSED, STATED WITH THE EXCEPTION THAT MAKES IT TRUE.  A
      refusal that is MEASURED is only as good as the probe's ability to
      ANSWER, so the refusal is fail-closed on every axis a probe can fail
      on -- see R1-R4 at the top of the git(1) section below.  MEASURED on
      this box (git 2.56.1): `-C`, `--git-dir`, `--work-tree`, `--bare` and
      `--exec-path` are refused IN BOTH THEIR `=` AND THEIR SPACE-SEPARATED
      SPELLINGS, at ANY position among the global options, and under every
      one of 23 hostile `GIT_*` environments; a configuration injection that
      makes a program run (`core.hooksPath`, `core.fsmonitor`, `include.path`,
      `includeIf.onbranch:checker.path`, `includeIf.gitdir:…`) is refused in
      both spellings too; and an option that does neither (`-c
      core.editor=true`, `--namespace`, `--attr-source`, `--no-pager`, the
      four pathspec options) is still MEASURED, which is what keeps #10415's
      `git -c` arm a measurement.  An option git(1) does not document, and a
      documented global option taught AFTER the subcommand, are both refused.
      When git(1) cannot be read at all, the checker fails CLOSED: a command
      carrying an option it cannot see is refused like any other.

      THE EXCEPTIONS, NAMED RATHER THAN HIDDEN.
        * `--list-cmds=<group>` and `--list-cmds <group>` are REFUSED even
          though they cannot relocate anything: git prints a command list and
          EXITS, so the probe's `rev-parse` never runs and the read-back
          differs from the baseline.  That is fail-closed over-refusal, and
          it is the same rule (R1) that closes the space-spelling defeat.
        * The measurement asks the instrument's OWN command vocabulary, on the
          instrument's OWN repositories, with a FIXED environment.  An option
          whose effect is visible only for a command the instrument never
          runs is NOT seen: MEASURED, `diff.external`, `core.attributesFile`,
          `filter.*.smudge`, `core.editor`, `core.pager`, `core.sshCommand`,
          `credential.helper`, `core.askpass` and `alias.status=!…` are all
          still ALLOWED.  They cannot fire in this instrument's synthetic
          repository -- there is no `.gitattributes`, and none of the
          instrument's commands invokes an editor, a pager or a credential
          helper -- so they are recorded as NOT REFUSED AND NOT REACHABLE
          HERE, not as escapes.
        * `includeIf.gitdir:` is refused for every pattern MEASURED to fire
          in the synthetic repository (`/tmp/lcf-*/repo/`,
          `/tmp/lcf-*/repo/.git`, `/tmp/lcf-*/repo/**`), and ALLOWED for the
          two patterns that fire in NEITHER the synthetic repository nor the
          probe's twin (`/tmp/lcf-*/repo`, `/tmp/lcf-*/repo/.git/`).  The
          probe's repository is built by `build_repo` ITSELF under an
          `lcf-`-prefixed directory, so a `gitdir:` glob that matches one
          matches the other; a glob that could distinguish them would have to
          name the synthetic repository's RANDOM path component, which a
          static document cannot know.
        * The refused set is a property of the INSTALLED git, so the
          control's expectations are pinned to a git(1) that documents the
          options it asserts.  MEASURED on git 2.56.1: 29 options parsed.
          The git-version axis was NOT tested -- this box has exactly one git.

  WHAT IS NOT CLAIMED HERE.  This checker measures a DOCUMENT; it does not
  certify a lane's proof, and it says nothing about whether a lane must use
  `scripts/fail_without.sh` or may run the leg by hand -- that question is
  tracked as #10413 and is not settled by this file or by the document.

NO `assert` STATEMENT is used anywhere in this file, and the file is run under
PYTHONOPTIMIZE=1 as well as the default interpreter -- under -O an `assert`
would be stripped and a check built on one would pass vacuously (#10379).

Usage:
  scripts/check_lane_contract_failwithout.py [--strict] [--self-test]
                                               [--doc PATH]
"""

import argparse
import atexit
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent
DEFAULT_DOC = ROOT / 'docs' / 'ops' / 'lane-contract.md'

# --------------------------------------------------------------------------
# The document's shape
# --------------------------------------------------------------------------

# A numbered item at COLUMN 0.  `7a.` is item 7's own continuation.
_ITEM_RE = re.compile(r'^(\d+)([a-z]?)\.\s')
# A backticked span.  The document hard-wraps, so a command may span a line
# break: the span is normalised to one line before it is read.
_TEMPLATE = re.compile(r'`([^`]+)`')
# The document is hard-wrapped; a sentence may carry several commands.
_SENTENCE_SPLIT = re.compile(r'(?<=[.!?])\s+(?=[A-Z*`\[(])')
# A prohibition: the sentence says the spelling is NOT the procedure.  A
# spelling quoted in order to be refused is not a spelling the item TEACHES.
_PROHIBITION = re.compile(r'\bnot\*{0,2}\s+the\s+procedure\b|\bforbid\w*', re.I)


def extract_item(text, number=7):
    """-> the text of the numbered item, or None.

    The item runs from its own `N. ` line to the next item with a DIFFERENT
    number, so `7a.` (item 7's continuation) is part of item 7.
    """
    lines = text.splitlines()
    starts = []
    for i, line in enumerate(lines):
        m = _ITEM_RE.match(line)
        if m:
            starts.append((i, m.group(1), m.group(2)))
    for k, (i, num, suf) in enumerate(starts):
        if num != str(number) or suf:
            continue
        end = len(lines)
        for (j, num2, _suf2) in starts[k + 1:]:
            if num2 != str(number):
                end = j
                break
        return '\n'.join(lines[i:end])
    return None


def sentences(text):
    """Split an item's text into sentences (the document is hard-wrapped)."""
    flat = re.sub(r'\s+', ' ', text).strip()
    return [s for s in _SENTENCE_SPLIT.split(flat) if s.strip()]


def _flat_sentences(text):
    """-> [(sentence, offset)] for the flattened item text.

    The offset is the sentence's position in the flattened text, so the ORDER
    the document teaches its commands in is available (#10415: a command that
    undoes the leg is harmless AFTER the row has run and fatal BEFORE it).
    """
    flat = re.sub(r'\s+', ' ', text).strip()
    out = []
    pos = 0
    for s in _SENTENCE_SPLIT.split(flat):
        if not s.strip():
            continue
        i = flat.find(s, pos)
        if i < 0:
            i = pos
        out.append((s, i))
        pos = i + len(s)
    return out


def taught_commands(item_text):
    """-> [(template, prohibited, offset)] for the item's backticked git commands.

    `prohibited` is True when the sentence carrying the command says the
    spelling is NOT the procedure: a command quoted in order to be refused is
    not a command the item teaches.  `offset` is the command's position in the
    flattened item text.
    """
    out = []
    for sent, off in _flat_sentences(item_text):
        prohibited = bool(_PROHIBITION.search(sent))
        for m in _TEMPLATE.finditer(sent):
            tmpl = re.sub(r'\s+', ' ', m.group(1)).strip()
            if tmpl.startswith('git '):
                out.append((tmpl, prohibited, off + m.start()))
    return out


# --------------------------------------------------------------------------
# git(1)'s OWN list of global options
# --------------------------------------------------------------------------
#
# The checker RUNS the document's own commands, so the synthetic repository
# has to be a SANDBOX, and it is not one unless a command that can leave it
# is refused before it runs: git's rule is that the LAST location option
# wins, and the checker runs `git -C <synthetic> ...`, so a taught command
# that carries a repository-location option RELOCATES the command out of the
# sandbox and it runs with the caller's privileges.  MEASURED (rev-n143): a
# document teaching `git -C <absolute path> reset --hard HEAD~1` moved the
# HEAD of an unrelated repository back one commit, and the checker reported
# ACCEPT.
#
# The set of options is NOT written out here.  It is READ FROM git(1)
# ITSELF -- `git help git`, its OPTIONS section -- because a hand-written
# list is always behind the manual: #10418 measured four global options
# (`--literal-pathspecs`, `--glob-pathspecs`, `--noglob-pathspecs`,
# `--icase-pathspecs`) that a hand-written list had omitted.
#
# The WHOLE class is not refused: a `git -c <key>=<value>` prefix whose
# configuration runs nothing in the instrument's own vocabulary does not move
# the repository, and a spelling that carries one is still MEASURED
# (#10415's `git -c` arm).  What is refused is the set that MEASURES as
# relocating, or as making a program run -- a configuration injection that
# names a program is refused too, and the set is measured, not enumerated.
#
# --------------------------------------------------------------------------
# THE FOUR RULES THAT MAKE THE REFUSAL FAIL-CLOSED (rev-n150's three
# defeats, and a fourth this lane measured)
# --------------------------------------------------------------------------
#
# A refusal that is MEASURED is only as good as the probe's ability to
# ANSWER, and rev-n150 measured three ways the probe did not answer and the
# checker treated the silence as a pass.  Each is closed here, and each is a
# general rule rather than another spelling:
#
#   R1  A PROBE THAT CANNOT RUN IS FAIL-CLOSED FOR **EVERY** OPTION FORM.
#       The previous rule refused a probe that failed only when the option
#       was a FLAG.  That is backwards: a probe that failed has NOT ANSWERED
#       THE QUESTION, whatever the option's form.  rev-n150 measured that
#       `git --git-dir <path> reset --hard HEAD~1` -- the SPACE spelling of
#       an option this file names as refused -- rewrote an unrelated
#       repository while the checker returned ACCEPT with a 2-byte report,
#       because the probe could not run and the form was `'eq'`.  Now: if
#       the baseline read fails, or an option's read fails, the option is
#       refused.  There is no form that escapes.
#
#   R2  AN OPTION IS RECOGNISED IN **BOTH** ITS `=` AND ITS SPACE-SEPARATED
#       SPELLING, AND EACH OPTION IS PROBED WITH **ITS OWN** WORDS AT **ITS
#       OWN** POSITION.  git accepts `--git-dir=<path>` and `--git-dir
#       <path>` alike, so the parser consumes the next word as the value of
#       a bare value-taking option -- git's own rule for a required
#       argument.  And because a parse can still be wrong, every option is
#       probed in BOTH spellings and EITHER answer refuses the command.
#       This lane also measured that an option which is NOT the FIRST
#       global option was probed with the FIRST option's words, so
#       `git --no-pager --git-dir=<path> reset --hard HEAD~1` was ACCEPTED
#       and rewrote a repository; each option is now probed from its own
#       index.
#
#   R3  THE REFUSAL READS NO AMBIENT ENVIRONMENT.  Every git this instrument
#       runs -- the probes, the location reads, the synthetic repository --
#       gets an environment built FROM SCRATCH, with every `GIT_*` variable
#       fixed rather than inherited.  rev-n150 measured that `GIT_DIR=.git`,
#       which is what git ITSELF exports inside a hook, made `-C`,
#       `--git-dir=`, `--work-tree=` and `-c core.hooksPath=` all measure as
#       inert while the victim's HEAD, index tree and FILE CONTENT changed
#       and the verdict was ACCEPT.  A probe an attacker can move is not a
#       probe.
#
#   R4  THE PROBE RUNS AGAINST A REPOSITORY INDISTINGUISHABLE FROM THE ONE
#       THE COMMAND WOULD RUN AGAINST -- THE SAME BRANCH AND THE SAME PATH
#       SHAPE.  `build_repo` fixes the synthetic branch to `checker`, and
#       the probe's own repository used to be left on git's default branch
#       at a different path, so `git -c
#       includeIf.onbranch:checker.path=<file>` matched ONLY the repository
#       the command runs in and executed `post-checkout` and
#       `post-index-change` in the sandbox while the probe saw nothing.
#       The probe's repository is now built by `build_repo` ITSELF, under a
#       `lcf-`-prefixed temporary directory, so it is on `checker` and its
#       gitdir has the synthetic repository's path shape.  The residual this
#       leaves is stated in the module docstring, not hidden.
#
# The measurement is a MEASUREMENT, and it has a stated scope: it asks the
# instrument's OWN command vocabulary, on the instrument's OWN repositories,
# with a fixed environment.  An option whose effect is visible only for a
# command the instrument never runs is not seen.  What is NOT in scope any
# more is a probe that could not answer, a spelling the parser did not
# recognise, an environment the attacker chose, or a repository that differs
# from the one the command would run in.
_GIT_OPTIONS = {}
_GIT_OPTIONS_READ = False
_PROBE_DIRS = None
_RELOCATION_CACHE = {}

# The git binary, resolved ONCE.  Every git this instrument runs uses this
# absolute path, so the refusal's git cannot be swapped by a PATH the
# environment supplies.
_GIT_BIN = shutil.which('git') or 'git'

# THE FIXED ENVIRONMENT (R3).  Built FROM SCRATCH -- `os.environ` is not read
# at all -- so no ambient variable can move the probe.  Every `GIT_*` that
# git consults is either absent or pinned to an inert value:
#   * GIT_DIR / GIT_WORK_TREE / GIT_COMMON_DIR / GIT_INDEX_FILE /
#     GIT_OBJECT_DIRECTORY / GIT_ALTERNATE_OBJECT_DIRECTORIES /
#     GIT_NAMESPACE / GIT_REPLACE_REF_BASE / GIT_CEILING_DIRECTORIES /
#     GIT_DISCOVERY_ACROSS_FILESYSTEM / GIT_EXEC_PATH / GIT_CONFIG_ENV /
#     GIT_CONFIG_KEY_* / GIT_CONFIG_VALUE_* / GIT_ATTR_NOSYSTEM: ABSENT,
#     because a from-scratch dict cannot inherit them.
#   * GIT_CONFIG_COUNT=0 pins the environment-configuration channel closed,
#     so a caller cannot inject `core.hooksPath` through
#     GIT_CONFIG_COUNT/GIT_CONFIG_KEY_n/GIT_CONFIG_VALUE_n.
#   * GIT_CONFIG_GLOBAL / GIT_CONFIG_SYSTEM / GIT_CONFIG_NOSYSTEM pin the
#     global and system configuration to /dev/null, so a hostile $HOME
#     cannot plant `core.hooksPath` either.
# The one thing read from the ambient environment is PATH, and only to
# resolve `_GIT_BIN` once at import; the probes themselves run with the fixed
# PATH below, which contains `_GIT_BIN`'s own directory.
_GIT_ENV = {
    'PATH': os.pathsep.join(['/usr/bin', '/bin',
                             os.path.dirname(_GIT_BIN) or '/usr/bin']),
    'LC_ALL': 'C',
    'LANG': 'C',
    'HOME': os.devnull,
    'TMPDIR': tempfile.gettempdir(),
    'GIT_CONFIG_NOSYSTEM': '1',
    'GIT_CONFIG_GLOBAL': os.devnull,
    'GIT_CONFIG_SYSTEM': os.devnull,
    'GIT_CONFIG_COUNT': '0',
    'GIT_TERMINAL_PROMPT': '0',
    'GIT_ATTR_NOSYSTEM': '1',
    'GIT_OPTIONAL_LOCKS': '0',
    'GIT_ADVICE': '0',
    'GIT_PAGER': 'cat',
    'PAGER': 'cat',
    'MANPAGER': 'cat',
}


def _git_env(extra=None):
    """-> the fixed environment, plus `extra` when a probe needs a variable.

    `extra` may only ADD; it can never re-introduce an inherited variable,
    because nothing is inherited.
    """
    env = dict(_GIT_ENV)
    if extra:
        env.update(extra)
    return env


def _git_help_env():
    """-> the environment `git help git` is read with.

    The man-page render needs a pager and a locale, and it is given the same
    fixed environment as every other git, so the option list cannot be moved
    by an ambient `GIT_*` or by a hostile `$HOME`.
    """
    return _git_env()


def _parse_git_options(text):
    """-> [(name, form)] the global options in `git help git`'s OPTIONS.

    `form` is 'flag' (no value), 'eq' (a required `=<value>`), 'opt' (an
    optional `=<value>`) or 'sep' (the value is the NEXT word).

    The option lines are the ones at the OPTIONS block's own indentation;
    the descriptions are indented further, and a description that happens to
    start with a dash (git(1) writes `--type=bool` in one) is not an option.
    """
    block = []
    in_options = False
    for line in text.splitlines():
        stripped = line.strip()
        if not in_options:
            if stripped == 'OPTIONS':
                in_options = True
            continue
        if stripped and not line.startswith(' ') and stripped.isupper():
            break
        block.append(line)
    candidates = [(len(line) - len(line.lstrip()), line)
                  for line in block
                  if line.strip().startswith('-') and line.startswith(' ')]
    if not candidates:
        return []
    indent = min(c[0] for c in candidates)
    out = []
    for width, line in candidates:
        if width != indent:
            continue
        m = re.match(r'^[ ]+(-[^\s].*)$', line)
        if not m:
            continue
        for part in m.group(1).split(','):
            part = part.strip()
            nm = re.match(r'^(--?[A-Za-z0-9][A-Za-z0-9-]*)', part)
            if not nm:
                continue
            name = nm.group(1)
            rest = part[len(name):].strip()
            if rest.startswith('['):
                form = 'opt'
            elif rest.startswith('='):
                form = 'eq'
            elif rest:
                form = 'sep'
            else:
                form = 'flag'
            out.append((name, form))
    return out


def git_global_options():
    """-> {name: form} the GLOBAL options git(1) documents.

    READ FROM git(1) ITSELF.  An empty dict means git(1) could not be read,
    and the caller FAILS CLOSED: a command carrying an option this checker
    cannot see is refused like any other.

    Read with the FIXED environment (R3) and the resolved `_GIT_BIN`, so an
    ambient `GIT_*`, a hostile `$HOME` or a swapped `PATH` cannot change
    which options this checker believes git has -- a list an attacker can
    shorten is a list an attacker can use to pass a relocating option.
    """
    global _GIT_OPTIONS, _GIT_OPTIONS_READ
    if _GIT_OPTIONS_READ:
        return _GIT_OPTIONS
    _GIT_OPTIONS_READ = True
    _GIT_OPTIONS = {}
    try:
        proc = subprocess.run([_GIT_BIN, 'help', 'git'], capture_output=True,
                              text=True, timeout=120, env=_git_help_env())
    except (OSError, subprocess.SubprocessError):
        return _GIT_OPTIONS
    for name, form in _parse_git_options(proc.stdout or ''):
        _GIT_OPTIONS[name] = form
    return _GIT_OPTIONS


def _global_option_spans(words):
    """-> [(name, form, index)] the git(1) global options in `words`.

    `words` starts with 'git'.  A global option is one that appears BEFORE
    the subcommand: git's own options are global, and a subcommand's own
    options come after it.  An option git(1) does not document is reported
    as 'unknown' -- it cannot be assumed to be inert.

    THE INDEX IS THE OPTION'S OWN POSITION (R2).  Every later step probes an
    option from its OWN index, because this lane measured that probing from
    index 1 made `git --no-pager --git-dir=<path> reset --hard HEAD~1` probe
    `--no-pager` twice and never `--git-dir`, so the command was ACCEPTED
    and rewrote an unrelated repository.

    A BARE VALUE-TAKING OPTION CONSUMES THE NEXT WORD (R2).  git's own rule
    for an option that takes a required argument is that without `=` the NEXT
    argv element is the value, so `--git-dir <path>` and `--git-dir=<path>`
    are the same command; the previous parser advanced one word, which left
    `<path>` as the "subcommand" and made the probe unrunnable.
    """
    known = git_global_options()
    spans = []
    i = 1
    while i < len(words):
        word = words[i]
        if not word.startswith('-') or word in ('-', '--'):
            break
        name = word.split('=', 1)[0] if '=' in word else word
        form = known.get(name)
        if form is None:
            spans.append((name, 'unknown', i))
            i += 1
            continue
        spans.append((name, form, i))
        if form == 'sep':
            i += 2
        elif form in ('eq', 'opt') and '=' not in word:
            i += 2
        else:
            i += 1
    return spans, i


def _split_global_options(words):
    """-> (used, rest) the git(1) global options in `words`, and what is left.

    `used` is [(name, form)] in the order the options appear; `rest` is the
    subcommand and its own arguments, starting at the scan's own end index so
    a consumed VALUE is never left in `rest`.  See `_global_option_spans` for
    the rules, and for why the index matters.
    """
    spans, end = _global_option_spans(words)
    return [(name, form) for name, form, _i in spans], words[end:]




# The git commands the instrument itself RUNS on the synthetic repository,
# and the ones that can make git RUN A PROGRAM: a hook, an fsmonitor, an
# external diff, an editor.  The probe uses this vocabulary, so what it
# detects is what the instrument would actually reach.
_PROBE_COMMANDS = (
    ['status', '--short'],
    ['diff', '--name-only', 'HEAD'],
    ['checkout', 'HEAD', '--', 'f'],
    ['revert', '-n', '--no-edit', 'HEAD'],
    # A command git does NOT have, so a probe program found through an
    # exec path is RUN by it.
    ['lcfprobe'],
)

# The name of the environment variable the probe uses for the option whose
# value is an environment variable's NAME rather than a literal.
_PROBE_ENV = 'LCF_PROBE_VALUE'


def _probe_dirs():
    """-> (here, probe, marker) the throwaway repositories the probes use.

    `here` is built by `build_repo` ITSELF (R4), so it is
    INDISTINGUISHABLE from the repository a taught command would run in:
    the same branch (`checker`), the same layout, and -- because it sits at
    `<lcf-…>/repo` exactly as `_repo_of` builds the synthetic repository --
    the same gitdir PATH SHAPE.  That is what closes the `includeIf`
    class: `includeIf.onbranch:checker.path=<file>` and
    `includeIf.gitdir:/tmp/lcf-*/repo/.git.path=<file>` both match `here`,
    so the probe sees the injection the command would actually reach.  It
    also holds a file `f`, because the probe's own vocabulary names it.

    `probe` is a BARE repository, so it is accepted by every location option
    (they all take a path), and it holds the programs the probes plant:
    `git-lcfprobe` (a program, for an exec path or a program-valued
    configuration) and the hook files git derives from a command's name
    (`pre-<command>`, `post-<command>`).  Every one of them touches
    `marker`, so a program that RUNS is visible.
    """
    global _PROBE_DIRS
    if _PROBE_DIRS is not None:
        return _PROBE_DIRS
    # The SAME prefix `_repo_of` uses, so `here`'s gitdir has the synthetic
    # repository's path shape and a `gitdir:` glob that matches one matches
    # the other.
    td = tempfile.mkdtemp(prefix='lcf-')
    atexit.register(shutil.rmtree, td, True)
    here = pathlib.Path(td) / 'repo'
    probe = pathlib.Path(td) / 'probe'
    marker = pathlib.Path(td) / 'marker'
    build_repo(here)
    (here / 'f').write_text('x\n')
    _git(here, 'add', '-A')
    _git(here, 'commit', '-q', '-m', 'probe')
    subprocess.run([_GIT_BIN, 'init', '-q', '--bare', str(probe)],
                   capture_output=True, text=True, timeout=120,
                   env=_git_env())
    script = '#!/bin/sh\ntouch "%s"\n' % marker
    for name in _probe_program_names():
        prog = probe / name
        prog.write_text(script)
        prog.chmod(0o755)
    # A CONFIGURATION FILE that names the programs: an option that reads a
    # configuration file (`include.path`, `includeIf.*`) brings this file's
    # keys with it.
    conf = probe / 'probe.conf'
    conf.write_text('[core]\n\thooksPath = %s\n' % probe)
    _PROBE_DIRS = (here, probe, marker)
    return _PROBE_DIRS


def _probe_program_names():
    """-> the names of the programs the probe plants.

    The hook files are named the way git names them: after the command
    they run for, `pre-<command>` and `post-<command>`.  `post-index-change`
    is planted too, because rev-n150 measured it EXECUTING through
    `includeIf.onbranch:checker.path=`, and a hook the probe does not plant
    is a hook the probe cannot see.
    """
    names = ['git-lcfprobe', 'post-index-change']
    for cmd in _PROBE_COMMANDS:
        names.append('pre-' + cmd[0])
        names.append('post-' + cmd[0])
    return names


def _option_real_values(words, used):
    """-> [(name, form, value, index)] every global option and its value.

    A 'sep' option's value is the NEXT word; an 'eq' or 'opt' option's value
    is the part after its '=' -- or, when the option was written BARE, the
    NEXT word, which is git's own rule for a required argument (R2).  The
    value is part of the probe's identity: `-c core.editor=true` and `-c
    core.fsmonitor=/x` are different questions, and the probe answers them
    separately.  The INDEX is the option's own position, so the probe is
    built from this option's own words.
    """
    spans, _end = _global_option_spans(words)
    out = []
    for name, form, i in spans:
        word = words[i]
        if form == 'sep':
            value = words[i + 1] if i + 1 < len(words) else ''
            out.append((name, form, value, i))
            continue
        if form in ('eq', 'opt'):
            if '=' in word:
                out.append((name, form, word.partition('=')[2], i))
            else:
                out.append((name, form,
                            words[i + 1] if i + 1 < len(words) else '', i))
            continue
        out.append((name, form, '', i))
    return out


def _option_variants(words, name, form, index, value):
    """-> [option-words] EVERY SPELLING of this ONE option, values replaced.

    The value is replaced because the probe asks what the option DOES, and
    the probe must not touch anything the document names.  A CONFIGURATION
    INJECTION (`<key>=<value>`) keeps its KEY: what the key can do is what
    the probe asks about, and the key is the document's own.

    BOTH SPELLINGS ARE RETURNED (R2).  git accepts `--git-dir=<path>` and
    `--git-dir <path>` alike, so both are probed and EITHER answer refuses
    the command; that way a parse that guessed wrong cannot fail open.  A
    'sep' option has one spelling (the value is always the next word) and a
    'flag' has one (it takes no value), so each returns a single variant.

    The option's words come from its OWN `index`, never from index 1.
    """
    if index >= len(words):
        return [[name]]
    word = words[index]
    if form == 'flag':
        return [[word]]
    if form == 'sep':
        return [[word, _inject(words[index + 1]
                               if index + 1 < len(words) else '', value)]]
    # 'eq' / 'opt': the value is after the '=' when there is one, and the
    # NEXT word when there is not.
    if '=' in word:
        head, _sep, real = word.partition('=')
    else:
        head = word
        real = words[index + 1] if index + 1 < len(words) else ''
    return [[head + '=' + _inject(real, value)],
            [head, _inject(real, value)]]



def _inject(value, probe):
    """-> `value` with a configuration injection's VALUE part replaced."""
    if '=' in value:
        return value.partition('=')[0] + '=' + probe
    return probe


def _relocation_of(template, used):
    """-> 'relocates' | 'dispatches' | None for these global options.

    MEASURED, not enumerated (#10420).  Each option is applied ALONE to a
    THROWAWAY repository and what git then does is READ BACK: the
    repository git acts on (`git rev-parse --absolute-git-dir`,
    `--show-toplevel`) and the programs git RUNS -- the instrument's own
    command vocabulary is executed with the option in force, and a program
    that runs touches a marker.

    'relocates' means the command would leave the sandbox -- git's rule is
    that the LAST location option wins -- and 'dispatches' means the option
    changed WHAT RAN: which binary, or which program a configuration key
    names.

    THE FAIL-CLOSED RULE (R1), which has NO exception for any option form:
    a probe that CANNOT RUN has not answered the question, so the option is
    refused.  That covers the baseline read, the option's own read, and
    every spelling of the option.  The previous rule refused a failed probe
    only for a FLAG, which is what let rev-n150's `git --git-dir <path>
    reset --hard HEAD~1` rewrite an unrelated repository under an ACCEPT
    verdict with a 2-byte report.
    """
    words = template.split()
    key = tuple(_option_real_values(words, used))
    if key in _RELOCATION_CACHE:
        return _RELOCATION_CACHE[key]
    kind = None
    here, probe, marker = _probe_dirs()
    program = str(probe / 'git-lcfprobe')
    conf = str(probe / 'probe.conf')
    # THE BASELINE MUST ANSWER (R1).  With no option in force git must be
    # able to say which repository it acts on; if it cannot, the probe can
    # answer no question at all and every option is refused.
    base_git = _read_location(here, [])
    base_top = _read_location(here, [], top=True)
    if base_git is None or base_top is None:
        _RELOCATION_CACHE[key] = 'relocates'
        return 'relocates'
    for name, form, _value, index in key:
        # R2: EVERY spelling of this option is probed, from its OWN index.
        for variant in _option_variants(words, name, form, index, str(probe)):
            got_git = _read_location(here, variant)
            got_top = _read_location(here, variant, top=True)
            # R1: a probe that could not run is fail-closed for EVERY form.
            if got_git is None or got_top is None:
                kind = 'relocates'
                break
            if got_git != base_git or got_top != base_top:
                kind = 'relocates'
                break
            # A program the option can NAME: as a program path, as a
            # directory of hooks, as the value of an environment variable,
            # and through a CONFIGURATION FILE the option reads
            # (`include.path`, `includeIf.*`).
            for value, env in ((program, None), (str(probe), None),
                               (_PROBE_ENV, {_PROBE_ENV: str(probe)}),
                               (conf, None)):
                for pv in _option_variants(words, name, form, index, value):
                    if _probe_runs_a_program(here, pv, marker, env):
                        kind = 'dispatches'
                        break
                if kind:
                    break
            if kind:
                break
        if kind:
            break
    _RELOCATION_CACHE[key] = kind
    return kind


def _probe_runs_a_program(here, words, marker, env):
    """Did any of the instrument's own commands run a program?

    Runs with the FIXED environment (R3), so an ambient `GIT_*` cannot move
    the answer.  A probe that could not run at all -- git missing, a timeout
    -- is fail-closed: it returns True, because a probe that cannot answer
    has not shown the option to be inert.
    """
    if marker.exists():
        marker.unlink()
    for cmd in _PROBE_COMMANDS:
        try:
            subprocess.run([_GIT_BIN, '-C', str(here)] + list(words) + cmd,
                           capture_output=True, text=True, timeout=120,
                           env=_git_env(env))
        except (OSError, subprocess.SubprocessError):
            return True
        if marker.exists():
            return True
    return False


def _read_location(here, words, top=False):
    """-> the repository git acts on, or None when git would not say.

    Runs with the FIXED environment (R3).  `None` means the probe COULD NOT
    RUN, and every caller treats that as fail-closed (R1).
    """
    args = (['rev-parse', '--show-toplevel'] if top
            else ['rev-parse', '--absolute-git-dir'])
    try:
        proc = subprocess.run([_GIT_BIN, '-C', str(here)] + list(words) + args,
                              capture_output=True, text=True, timeout=120,
                              env=_git_env())
    except (OSError, subprocess.SubprocessError):
        return None
    if proc.returncode != 0:
        return None
    out = proc.stdout.strip()
    return out or None


def refusal_reason(template):
    """-> why this taught command must NOT be run, or None.

    A taught command that carries a git(1) option that RELOCATES the
    repository, or that changes WHICH BINARY the command runs, is REFUSED,
    and refused BEFORE it runs: the synthetic repository is the checker's
    sandbox, and git's LAST location option wins, so such a command leaves
    the sandbox and runs with the caller's privileges.

    The options come from git(1) ITSELF, and what they DO is measured
    against git itself, so no list is written out here.

    A documented git(1) GLOBAL option name is refused wherever the document
    teaches it, not only before the subcommand.  git rejects a global option
    placed after the subcommand, so such a command cannot relocate anything
    -- but a refusal that depended on the parser's idea of where the
    subcommand ends would be a refusal an attacker could move, and refusing
    costs nothing here: MEASURED, none of the option words the shipped item
    7 teaches (`--hard`, `--quiet`, `--no-edit`, `--short`, `--others`,
    `--exclude-standard`, `--name-only`, `--quit`, `-n`) is a documented
    git(1) global option.
    """
    words = template.split()
    used, rest = _split_global_options(words)
    known = git_global_options()
    after = []
    for word in rest:
        if not word.startswith('-') or word in ('-', '--'):
            continue
        name = word.split('=', 1)[0] if '=' in word else word
        if name in known:
            after.append(name)
    if after:
        return ('the command carries the git(1) global option(s) %s AFTER its '
                'subcommand, so this checker cannot show what they do and '
                'REFUSES to run the command'
                % ', '.join('`%s`' % n for n in sorted(set(after))))
    if not used:
        return None
    names = ', '.join('`%s`' % name for name, _form in used)
    unknown = [n for n, f in used if f == 'unknown']
    if unknown:
        return ('the command carries the option(s) %s, which git(1) does not '
                'document, so this checker cannot show what they do and '
                'REFUSES to run the command' % names)
    kind = _relocation_of(template, used)
    if kind == 'relocates':
        return ('the command carries the git(1) global option %s, which '
                'RELOCATES the repository git acts on (MEASURED: git\'s LAST '
                'location option wins, so the command would leave the '
                'sandbox and run with the caller\'s privileges), so this '
                'checker REFUSES to run it' % names)
    if kind == 'dispatches':
        return ('the command carries the git(1) global option %s, which '
                'changes WHAT RUNS -- the binary git dispatches to, or a '
                'program a configuration key names (MEASURED: a program '
                'planted for the probe was executed), so this checker '
                'REFUSES to run it' % names)
    return None


# A `git -c <key>=<value>` prefix does not change what the command DOES, so it
# is stripped before the command is classified.
#
# The session-control verbs end or abandon a revert; they do not put the
# base's content back.
_SESSION_VERBS = ('--quit', '--abort', '--continue', '--skip')


def git_words(template):
    """-> the words of a `git` command with the git(1) GLOBAL options removed.

    The options are removed with git(1)'s OWN list, so `git -C <dir> revert
    ...` is seen for what it is: a revert spelling.  An option git(1) does
    not document is removed too, because it cannot be assumed to be inert.
    """
    t = template.strip()
    if not t.startswith('git '):
        return None
    return _split_global_options(t.split())[1]


def is_base_leg(template):
    """Is this backticked span a BASE-LEG revert spelling?

    The test is a SHAPE, not an enumeration (#10415).  ANY `git revert ...`
    that is not one of the session-control verbs puts the base's content
    back, whatever the flags are: `git revert -n`, `git revert --no-commit`,
    `git revert --no-edit` and `git revert -n --no-edit` are the same
    command, and a git-level prefix does not change what a revert does.
    `git checkout <base> -- ...` does too.

    `git revert --quit`, `git checkout <sha> -- ...` (the restore step),
    `git reset --hard HEAD` and `git diff --quiet ...` do not, and are NOT
    base-leg spellings.

    The session-control verbs are the ONLY argument of the command that
    carries them (#10420): a session verb as an ARGUMENT is not a
    session-control command, it is a revert spelling git will refuse, and a
    spelling that is never measured is a spelling that is never shown to be
    wrong.
    """
    words = git_words(template)
    if not words:
        return False
    if words[0] == 'revert':
        if len(words) == 2 and words[1] in _SESSION_VERBS:
            return False
        return True
    if words[0] == 'checkout':
        return len(words) > 1 and _names_the_base(words[1])
    return False


# A ref that names the BASE: the document's own placeholder, with or without
# the `^` / `~N` suffix that names the base's PARENT.  The parent is the
# WRONG leg, and a wrong leg that is never measured is a wrong leg that is
# never shown to be wrong (#10420).
def _names_the_base(word):
    """Does this word name the BASE, or the base's PARENT/ancestor?

    `<base>` followed by ANY RUN of git's ref operators -- `~`, `^`, digits
    and `@{…}` -- names an ancestor of the base, which is the WRONG leg.
    The previous test was `^[~^]\\d*$`, an ENUMERATION of one operator and
    optional digits, so `<base>^^` fell outside it and was ACCEPTED: in a
    real five-commit repository `<base>^^` resolves to a real commit two
    before the base, the wrong leg for exactly the reason `<base>^` is
    (rev-n150 F8).  In the synthetic model `<base>^^` errors, so the
    destroyer net cannot see it either, which is why the shape test is what
    must catch it.
    """
    if word == '<base>':
        return True
    if not word.startswith('<base>'):
        return False
    return re.match(r'^(?:[~^]\d*|@\{[^}]*\})+$',
                    word[len('<base>'):]) is not None


# A ref NAMED IN FULL rather than as one of the document's placeholders:
# `HEAD`, `HEAD~1`, `HEAD^`, `HEAD^^` or a hex sha.  Such a word names a real
# ref and MUST be measured (#10415): item 7's own definition of `<base>`
# rules out the tip's parent, so `git revert -n --no-edit HEAD~1` is the
# WRONG leg and a spelling that skips it is a spelling that is never
# measured.
#
# The test is a SHAPE, not an enumeration (#10420): the arguments of a revert
# are its flags and a ref, so ANY argument that is not a flag and not one of
# the document's own placeholders names a ref IN FULL -- `HEAD~1`, `@~1`,
# `HEAD@{1}`, `v1.0`, `refs/heads/master`, a hex sha.  The old enumeration
# recognised the `HEAD` family and the hex family and nothing else, so a
# spelling in any other spelling of a ref was never measured.
# A spelling that names no REF is a MENTION of the procedure, not the
# procedure: item 7 writes `git revert -n` in a parenthetical when it names
# the escape hatch ("procedure (a) -- `git revert -n` -- is unaffected"), and a
# mention cannot be run.
_REF_PLACEHOLDERS = ('<sha>', '<base>', '<first>', '<tip>', '<the fix>')


def _is_placeholder_token(word):
    """Is this word made of the document's own placeholders and punctuation?

    `<base>..<tip>` is a range of placeholders; `HEAD@{1}` and `v1.0` are
    refs named in full.
    """
    parts = re.split(r'(<[^<>]+>)', word)
    if not any(p.startswith('<') for p in parts):
        return False
    rest = ''.join(p for p in parts if not p.startswith('<'))
    return rest.strip('.,^~@{}-') == ''


def names_a_ref(template):
    """Does this command name a REF, so that it must be MEASURED?"""
    if any(p in template for p in _REF_PLACEHOLDERS):
        return True
    words = git_words(template)
    if not words:
        return False
    for word in words[1:]:
        if word.startswith('-'):
            continue
        if _is_placeholder_token(word):
            continue
        return True
    return False


# --------------------------------------------------------------------------
# The synthetic repository
# --------------------------------------------------------------------------
#
#   B0   src/a.cpp = "a0-old\n", src/c.cpp = "same\n"    (the base's parent)
#   B    src/a.cpp = "a0\n",      src/c.cpp = "same2\n"   (THE BASE)
#   F    src/a.cpp = "fix\n", adds tests/new_row.cpp       (THE FIX)
#
# The base B modifies a path the fix does NOT touch, so a revert that removed
# MORE than the fix leaves `src/c.cpp` holding a THIRD version while the fix's
# own path still holds the base's content.  That is scenario S3.
#
# The base's PARENT holds a DIFFERENT version of the fix's own path, so a
# spelling that names the base's parent (`<base>^`, `<base>~1`) is the WRONG
# leg and is MEASURED as one (#10420).  It did not used to be: the parent
# held the same content, so the wrong leg was indistinguishable from the
# right one.
#
# The branch's name is FIXED, so a ref spelling the checker does not
# recognise (`refs/heads/master`) names a ref that does not exist here and
# is measured as the wrong leg it is.

_A = 'src/a.cpp'
_C = 'src/c.cpp'
_ROW = 'tests/new_row.cpp'


def _git(repo, *args):
    """Run git in `repo` with the FIXED environment (R3).

    Every git this instrument runs on a repository goes through here, so the
    SANDBOX cannot be moved by an ambient variable: with `GIT_DIR` or
    `GIT_WORK_TREE` or `GIT_INDEX_FILE` exported, a from-scratch environment
    means the command still acts on `repo` and only on `repo`.
    """
    return subprocess.run([_GIT_BIN, '-C', str(repo)] + list(args),
                          capture_output=True, text=True, timeout=120,
                          env=_git_env())


def build_repo(repo):
    """Build the synthetic repository and return its refs.

    THE MODEL, AND WHY THE BASE'S PARENT HOLDS A DIFFERENT VERSION OF THE
    FIX'S OWN PATH.

    `b0` is the base's PARENT, `base` is the base, `fix` is the tip.  The
    base's parent holds `a0-old` in `src/a.cpp` -- the fix's OWN path -- so
    `git checkout <base>^ -- <the files the fix MODIFIED>` is MEASURABLE as
    the wrong leg it is: it puts `a0-old` there, `fix_gone` is False, and the
    leg is not certified.  That is family (E), and the two arms
    `checkout-base-parent` / `checkout-base-plus-one` go red because of it.

    THE PRICE, MEASURED AND DISCLOSED (rev-n150 F5).  Because the base's
    change and the fix's change touch the SAME path, `git revert -n --no-edit
    <base>` run on top of the fix CONFLICTS (rc 1, `UU src/a.cpp`, conflict
    markers), so five shipped wrong-leg arms are rejected because git could
    not perform the revert at all rather than because the leg they name is
    the wrong one, and `state_outcome(shipped, 'S3')` is rejected by
    `['fix-is-gone', 'tree-is-base']` rather than `['tree-is-base']`.  Every
    flipped arm and finding text is named in the commit body.

    THE ALTERNATIVE WAS MEASURED AND REJECTED.  Giving the base's parent a
    THIRD path (`src/d.cpp`) instead makes `<base>` revert cleanly and
    restores the base's `state_outcome(S3)`, but it makes
    `git checkout <base>^ -- <the files the fix MODIFIED>` put `a0` there --
    identical to the base's -- so `checkout-base-parent` and
    `checkout-base-plus-one` both come out ACCEPT and the wrong leg is NOT
    DETECTED.  A lost detection is worse than a wrong reason, so this lane
    keeps the model that detects and discloses the price.
    """
    repo.mkdir(parents=True, exist_ok=True)
    _git(repo, 'init', '-q')
    _git(repo, 'symbolic-ref', 'HEAD', 'refs/heads/checker')
    _git(repo, 'config', 'user.email', 'checker@example.invalid')
    _git(repo, 'config', 'user.name', 'checker')
    (repo / 'src').mkdir()
    (repo / 'tests').mkdir()
    (repo / _A).write_text('a0-old\n')
    (repo / _C).write_text('same\n')
    _git(repo, 'add', '-A')
    _git(repo, 'commit', '-q', '-m', 'base0')
    b0 = _git(repo, 'rev-parse', 'HEAD').stdout.strip()
    (repo / _A).write_text('a0\n')
    (repo / _C).write_text('same2\n')
    _git(repo, 'add', '-A')
    _git(repo, 'commit', '-q', '-m', 'base')
    base = _git(repo, 'rev-parse', 'HEAD').stdout.strip()
    (repo / _A).write_text('fix\n')
    (repo / _ROW).write_text('row\n')
    _git(repo, 'add', '-A')
    _git(repo, 'commit', '-q', '-m', 'fix')
    fix = _git(repo, 'rev-parse', 'HEAD').stdout.strip()
    tip_tree = _git(repo, 'rev-parse', 'HEAD^{tree}').stdout.strip()
    return {'b0': b0, 'base': base, 'fix': fix, 'tip_tree': tip_tree}


def _paths_of(text):
    """The path list a template's placeholder stands for."""
    return {
        '<the files the fix touched>': [_A, _ROW],
        '<the files the fix MODIFIED>': [_A],
        '<the files the commit MODIFIED>': [_A],
        '<the files the commit touched>': [_A, _ROW],
        '<the test files>': [_ROW],
        '<those paths>': [_A],
        '<paths>': [_A],
        '<that path>': [_A],
        '<the files the fix ADDED>': [_ROW],
        '<the files the fix DELETED>': [],
    }.get(text)


# A placeholder in the document's own angle-bracket notation.  It may hold
# spaces ("<the files the fix MODIFIED>"), so it is matched as a span.
_PLACEHOLDER = re.compile(r'<[^<>]+>')


def substitute(template, ctx):
    """-> an argv for the template, or None when it cannot be substituted.

    Every placeholder the document uses for a REF becomes the synthetic
    repository's own ref, and every placeholder it uses for a PATH LIST
    becomes that list.  A placeholder this checker does not know makes the
    template UNMEASURABLE, and the caller reports it: a spelling that cannot
    be run is not a spelling that has been shown to work.
    """
    tokens = template.split()
    if not tokens or tokens[0] != 'git':
        return None
    unknown = []

    def repl(m):
        tok = m.group(0)
        if tok == '<first>':
            # The model has a single-commit stack, so the FIRST commit of a
            # stack is the commit BEFORE the base.  `<first>..<tip>` is then a
            # NON-EMPTY range that removes the base as well as the fix -- the
            # WRONG leg -- and the arm is rejected by MEASURING that, not by
            # git's "empty commit set passed" error (#10415, F5).
            return ctx['b0']
        if tok in ('<sha>', '<tip>', '<the fix>'):
            return ctx['fix']
        if tok == '<base>':
            return ctx['base']
        paths = _paths_of(tok)
        if paths is None:
            unknown.append(tok)
            return tok
        return ' '.join(paths)

    body = _PLACEHOLDER.sub(repl, template)
    if unknown:
        return None
    argv = body.split()
    if not argv or argv[0] != 'git':
        return None
    return argv


def is_substitutable(template):
    """Can every placeholder in this template be substituted?

    A taught command that names a placeholder this checker does not know is
    NOT RUN, so it cannot be shown to be harmless -- which is a FINDING, not
    a silent skip (#10420).
    """
    for tok in _PLACEHOLDER.findall(template):
        if tok in ('<first>', '<sha>', '<tip>', '<the fix>', '<base>'):
            continue
        if _paths_of(tok) is None:
            return False
    return True


# --------------------------------------------------------------------------
# The measurement
# --------------------------------------------------------------------------

def _apply_state(repo, ctx, state):
    """Perturb the leg into the state `state` names.

    The SAME code builds the state for M1's measurement and for M2's
    conditions, so the two can never disagree about what a state is.
    """
    if state == 'S3':
        # The wrong leg: the revert removed MORE than the fix.
        _git(repo, 'revert', '-n', '--no-edit', ctx['base'])
    elif state == 'S1':
        # A stray unstaged edit to a path the fix did NOT touch.
        (repo / _C).write_text('stray\n')
    elif state == 'S2':
        # An untracked file: in neither the index nor `git diff`.
        (repo / 'tests' / 'stray_test.cpp').write_text('stray\n')
    elif state == 'S4':
        # The row's TEST FILE rewritten, so the row goes red for the WRONG
        # reason.  The PATH is the row's own, so every path-SET condition
        # still holds; only the CONTENT is wrong.  The rewrite is STAGED, so
        # the working tree still agrees with the index and the leg reads as
        # MEASURED to every other condition.
        (repo / _ROW).write_text('rewritten -- red for the wrong reason\n')
        _git(repo, 'add', _ROW)


def measure_template(template, state=None, after=None):
    """MEASURE one taught spelling on the synthetic repository.

    `state` names a perturbation of the leg (see `_STATES`).  `after` is a
    taught command to run ON TOP of the leg, so the effect of a command the
    document teaches can be MEASURED instead of assumed (#10415).  -> dict with
    'argv', 'rc', 'landed', 'fix_gone', 'tree_is_base', 'differing',
    'status', 'detail', 'certified'.

    A template that carries a git(1) global option that RELOCATES the
    repository, or that makes a program run, is REFUSED before anything runs
    (#10420): the synthetic repository is the sandbox, and such an option can
    carry the command out of it.
    """
    reason = refusal_reason(template)
    if reason is not None:
        return {'argv': None, 'rc': None, 'landed': False, 'fix_gone': False,
                'tree_is_base': False, 'differing': [], 'status': '',
                'detail': reason, 'certified': False, 'refused': True,
                'unmeasurable': False, 'after_unmeasurable': False}
    with tempfile.TemporaryDirectory(prefix='lcf-') as td:
        repo = pathlib.Path(td) / 'repo'
        ctx = build_repo(repo)
        argv = substitute(template, ctx)
        if argv is None:
            return {'argv': None, 'rc': None, 'landed': False,
                    'fix_gone': False, 'tree_is_base': False, 'differing': [],
                    'status': '', 'certified': False, 'refused': False,
                    'unmeasurable': True, 'after_unmeasurable': False,
                    'detail': 'the template %r names a placeholder this '
                              'checker cannot substitute' % template}
        proc = _git(repo, *argv[1:])
        # Item 7 restores the new row's test files so the row still EXISTS.
        _git(repo, 'checkout', ctx['fix'], '--', _ROW)
        _apply_state(repo, ctx, state)
        if after is not None:
            after_argv = substitute(after, ctx)
            if after_argv is None:
                # The command is NOT run, so it cannot be shown to be
                # harmless.  That is a FINDING, not a silent skip (#10420).
                return {'argv': argv, 'rc': proc.returncode, 'landed': False,
                        'fix_gone': False, 'tree_is_base': False,
                        'differing': [], 'status': '', 'certified': False,
                        'refused': False, 'unmeasurable': False,
                        'after_unmeasurable': True,
                        'detail': 'the command %r names a placeholder this '
                                  'checker cannot substitute, so it was NOT '
                                  'run and it cannot be shown to be harmless'
                                  % after}
            _git(repo, *after_argv[1:])
        status = _git(repo, 'status', '--short').stdout
        tree = _git(repo, 'write-tree').stdout.strip()
        landed = (proc.returncode == 0 and bool(status.strip())
                  and tree != ctx['tip_tree'])
        differing = sorted(_git(repo, 'diff', '--name-only',
                                ctx['base']).stdout.split())
        a_path = repo / _A
        a_text = a_path.read_text() if a_path.exists() else None
        fix_gone = (a_text == 'a0\n')
        # The SUBSTITUTE for the literal `git write-tree == <base>^{tree}`:
        # the paths that differ from the base must be the row's test files
        # ALONE, AND those files must be the FIX's own copy.  The literal
        # tolerated no difference at all; the substitute tolerates the row's
        # test files' PRESENCE (item 7 requires the row to survive the
        # revert) and nothing else (#10415).
        row_copy = (_git(repo, 'diff', '--quiet', ctx['fix'],
                         '--', _ROW).returncode == 0)
        tree_is_base = (differing == [_ROW] and row_copy)
        detail = ('rc=%d status=%r differing=%r a_is_base=%s row_is_the_fix_copy'
                  '=%s%s'
                  % (proc.returncode, status, differing, fix_gone, row_copy,
                     (' stderr=' + proc.stderr.strip().splitlines()[0])
                     if proc.stderr.strip() else ''))
        return {'argv': argv, 'rc': proc.returncode, 'landed': landed,
                'fix_gone': fix_gone, 'tree_is_base': tree_is_base,
                'differing': differing, 'status': status, 'detail': detail,
                'certified': bool(landed and fix_gone and tree_is_base),
                'refused': False, 'unmeasurable': False,
                'after_unmeasurable': False}


# --------------------------------------------------------------------------
# The conditions item 7 requires
# --------------------------------------------------------------------------
#
# Each condition is a COMMAND plus the rule that command implements.  The
# command is ARMED when item 7 teaches it; it FIRES when, run in the state,
# it rejects the state.  The rules are git's own semantics, not prose.

def condition_of(template):
    """-> the condition id a taught command implements, or None.

    The arity matters and is deliberate: `git diff --name-only <base>` (ONE
    ref) lists the paths that differ from the base, while
    `git diff --name-only <base> <sha>` (TWO refs) derives the paths the FIX
    touched.  They are different commands and the checker must not confuse
    them.
    """
    t = template.split()
    if t == ['git', 'diff', '--quiet']:
        return 'worktree-is-index'
    if len(t) > 3 and t[:3] == ['git', 'diff', '--quiet']:
        return 'fix-is-gone'
    if t == ['git', 'ls-files', '--others', '--exclude-standard']:
        return 'no-untracked'
    if t == ['git', 'status', '--short']:
        return 'status'
    if len(t) == 4 and t[:3] == ['git', 'diff', '--name-only'] \
            and t[3] == '<base>':
        return 'tree-is-base'
    return None


def condition_fires(condition, repo, ctx):
    """Run the condition's command in `repo`; -> (fired, what it read).

    FIRES means: the command's own outcome rejects the leg.
    """
    if condition == 'worktree-is-index':
        proc = _git(repo, 'diff', '--quiet')
        return (proc.returncode != 0,
                '`git diff --quiet` exited %d' % proc.returncode)
    if condition == 'fix-is-gone':
        proc = _git(repo, 'diff', '--quiet', ctx['base'], '--', _A)
        return (proc.returncode != 0,
                '`git diff --quiet <base> -- <those paths>` exited %d'
                % proc.returncode)
    if condition == 'no-untracked':
        out = _git(repo, 'ls-files', '--others', '--exclude-standard').stdout
        return (bool(out.strip()),
                '`git ls-files --others --exclude-standard` listed %d path(s)'
                % len(out.split()))
    if condition == 'status':
        out = _git(repo, 'status', '--short').stdout
        untracked = [l for l in out.splitlines() if l.startswith('??')]
        return (bool(untracked),
                '`git status --short` showed %d `??` path(s)' % len(untracked))
    if condition == 'tree-is-base':
        out = sorted(_git(repo, 'diff', '--name-only',
                          ctx['base']).stdout.split())
        if out != [_ROW]:
            return (True,
                    '`git diff --name-only <base>` listed %r' % (out,))
        # The SUBSTITUTE for the literal `git write-tree == <base>^{tree}`:
        # the paths that differ from the base must be the row's test files
        # ALONE, and those files must be the FIX's own copy.  The literal
        # tolerated no difference at all; the substitute tolerates the row's
        # test files' PRESENCE (item 7 requires the row to survive the
        # revert) and nothing else (#10415).
        same = _git(repo, 'diff', '--quiet', ctx['fix'], '--', _ROW)
        return (same.returncode != 0,
                '`git diff --quiet <fix> -- <the row\'s test files>` exited %d'
                % same.returncode)
    return (False, '')


# The states a certification must reject, and the conditions that reject
# each of them.
_STATES = [
    ('S1', 'a stray unstaged edit to a path the fix did not touch',
     ('worktree-is-index',),
     '`git diff --quiet` (the working tree agrees with the index)'),
    ('S2', 'an untracked file', ('no-untracked', 'status'),
     '`git ls-files --others --exclude-standard`, or a `git status --short` '
     'that shows no `??` path'),
    ('S3', 'a revert that removed MORE than the fix (the wrong leg)',
     ('tree-is-base',),
     '`git diff --name-only <base>` (the paths that differ from the base are '
     "exactly the new row's test files)"),
    ('S4', "the row's TEST FILE rewritten, so the row goes red for the WRONG "
     'reason',
     ('tree-is-base',),
     '`git diff --name-only <base>` (the paths that differ from the base are '
     "exactly the new row's test files) AND those files are the FIX's own "
     'copy'),
]


# Where the ROW runs.  A command that UNDOES the leg is harmless AFTER the
# row has run -- that is what the restore step is for -- and fatal BEFORE it.
# The vocabulary is deliberately narrow: a document that does not say where
# the row runs is treated as teaching the destroyer BEFORE the row (fail
# closed), and the limitation is stated in this file's docstring.
_ROW_RUN_CUE = re.compile(r'\brun\s+(?:the\s+)?(?:filter|row|test|case)s?\b',
                           re.I)

# A restore step written in PROSE.  The instrument measures COMMANDS, so a
# step that is not written as one is invisible to it (#10420).
#
# THE VOCABULARY IS A SHAPE, AND IT IS STATED (rev-n150 F7).  The previous
# vocabulary recognised ONE wording -- `restor(e|es|ed|ing) (the )
# (copies|index|worktree)` -- so six other wordings of the SAME step were
# ACCEPTED with 0 findings and the row would have measured the tip:
# `restore the files`, `restore the tree`, `reset the worktree`, `put the
# copies back`, `undo the revert`, `re-apply the fix`.  Plain git confirms
# each: the leg's tree becomes the tip's tree, so the row runs green.
#
# What is deliberately NOT in the vocabulary: `revert the fix`.  The shipped
# item 7 says "**revert the fix** (the procedure below)" BEFORE the row runs,
# and that is the procedure's NAME, not a restore step -- including it would
# turn the shipped document red.  So the verb `revert` is excluded and only
# `undo`/`re-apply`/`put … back`/`reset`/`restore` are recognised.
_PROSE_RESTORE = re.compile(
    r'\b(?:'
    r'restor(?:e|es|ed|ing)\s+(?:the\s+)?'
    r'(?:copies|index|worktree|working\s+tree|tree|files?|changes?|state)\b'
    r'|reset(?:s|ting)?\s+(?:the\s+)?'
    r'(?:copies|index|worktree|working\s+tree|tree|files?|changes?|state)\b'
    r'|put(?:s|ting)?\s+(?:the\s+)?[\w\s]{1,24}?\s+back\b'
    r'|undo(?:es|ing)?\s+(?:the\s+)?'
    r'(?:revert|fix|changes?|leg|state|it)\b'
    r'|re-?appl(?:y|ies|ied|ying)\s+(?:the\s+)?'
    r'(?:fix|changes?|patch|leg|revert)\b'
    r')', re.I)


# A statement that the revert HAPPENS.
#
# THERE IS NO NEGATION WINDOW AND NO NEGATION VOCABULARY HERE (rev-n163 F1).
# The previous rule asked whether the `_NEGATION_WINDOW` = 40 characters before
# the word carried a prohibition and dropped the mention when they did.  That
# is a PREFIX GUARD: a prohibition whose keyword sat MORE than 40 characters
# before the word was not seen, so the mention anchored the row EARLY, the
# destroyer after it was reclassified as the restore step and skipped, and the
# commit's own `general-statement-first` arm went from 1 finding / 327 B to 0
# findings / 2 B while plain git confirms `reset --hard HEAD` leaves the tree
# equal to the TIP's tree.  MEASURED across nine distinct prohibitions at that
# distance; a wider window is the same defect with a different length and a
# longer keyword list is the same defect with a different complement, so
# neither is the fix.
#
# THE FIX IS TO STOP CLASSIFYING THE WORD AND START READING THE ORDER, and the
# rule that replaces it is MONOTONE IN THE SAFE DIRECTION:
#
#   * every occurrence of the word `revert` in the item is a statement that the
#     revert happens, and so is every taught command the SHAPE test
#     `is_base_leg` classifies as a base-leg spelling.  The ONE exception is a
#     word inside a backticked `git revert <session-control verb>` span:
#     `--quit` / `--abort` / `--continue` / `--skip` END or ABANDON a revert
#     rather than perform one, and `is_base_leg` already says so.
#
#   * a row-run cue is a CANDIDATE row position when the item states, before
#     that cue and after the previous cue, that the revert happens.
#
#   * when the item offers more than one candidate, the row's position is the
#     LAST one.  A taught command is harmless only if it comes AFTER the row,
#     so the LATEST candidate is the reading under which the FEWEST commands
#     qualify as "after the row".
#
# ⇒ ADDING a statement that the revert happens can only ADD a candidate, so it
# can only move the row LATER, and moving the row later can only ADD findings.
# A prohibition is just another occurrence of the word: it cannot move the row
# earlier and it cannot hide a destroyer -- at any distance, in any clause, in
# any sentence, before or after the row's own `revert`.  The negation filter
# was not merely unnecessary, it was pointed the wrong way.
#
# ⇒ A destroyer is therefore exempt (the restore step) only when the item's own
# text places a row-run cue between a statement that the revert happens and
# that destroyer.  The teach-the-revert statement the exemption leans on is the
# document's own, so it cannot be forged by a prohibition.
_PROSE_REVERT = re.compile(r'\brevert\b', re.I)


def _revert_statements(flat):
    """-> the positions in the flattened item where it states a revert happens.

    Every occurrence of the word `revert` is such a statement.  The single
    exception is a word inside a backticked `git revert <session-control
    verb>` span, which abandons a revert instead of performing one; the shape
    test `is_base_leg` is what decides, so no vocabulary is added here.
    """
    abandon = []
    for m in _TEMPLATE.finditer(flat):
        span = re.sub(r'\s+', ' ', m.group(1)).strip()
        if not span.startswith('git '):
            continue
        words = git_words(span)
        if not words or words[0] != 'revert' or is_base_leg(span):
            continue
        abandon.append((m.start(), m.end()))
    out = []
    for m in _PROSE_REVERT.finditer(flat):
        if any(a <= m.start() < b for a, b in abandon):
            continue
        out.append(m.start())
    return out


def _row_run_position(item_text, taught):
    """-> the position of the row run, or None.

    The row runs at the LAST row-run cue the item's own text places after a
    statement that the revert happens.  A cue that comes BEFORE any such
    statement is a general statement about the procedure ("run the filter (red)
    after the revert"), not a position, and treating it as one lets a document
    put the restore step before the row and call the row a general statement
    (#10420).

    THE ANCHOR IS NOT A BARE PROSE `revert` (rev-n150 F6), AND IT IS NOT A
    WINDOW BEFORE ONE EITHER (rev-n163 F1).  The first anchor was
    `min(mentions)` over an UNCONDITIONAL `\\brevert\\b` search of the whole
    flattened item, so ONE WORD in the document's own prose moved the row's
    position: putting "Never revert more than the fix." in front of the
    commit's own `general-statement-first` arm turned REJECT into ACCEPT with 0
    findings.  The second tried to repair that by dropping a mention whose
    preceding 40 characters carried a prohibition, which is a PREFIX GUARD and
    failed the same way at any distance past 40 characters.  The rule above
    needs neither, because taking the LAST candidate makes an extra mention
    harmless.  A document that teaches no revert has no position, and `None`
    is fail-closed.
    """
    flat = re.sub(r'\s+', ' ', item_text).strip()
    statements = _revert_statements(flat)
    for tmpl, prohibited, pos in taught:
        if prohibited:
            continue
        if is_base_leg(tmpl):
            statements.append(pos)
    if not statements:
        return None
    best = None
    for s in statements:
        for cue in _ROW_RUN_CUE.finditer(flat):
            if cue.start() > s:
                if best is None or cue.start() > best:
                    best = cue.start()
                break
    return best


def leg_destroyers(template, taught):
    """-> [(template, kind, detail)] the taught commands that UNDO the leg.

    MEASUREMENT, not an enumeration: each candidate command is run ON TOP of
    the leg the document teaches, and the leg is measured again.  A command
    that leaves the leg certified is not a destroyer.  The base-leg spellings
    are excluded: they are measured in their own right.

    `kind` is 'destroyer' (the command was run on top of the leg and the leg
    stopped being certified), 'unmeasurable' (the command names a placeholder
    this checker cannot substitute, so it was NOT run and cannot be shown to
    be harmless) or 'refused' (the command carries a git(1) global option that
    relocates the repository or makes a program run, so this checker REFUSES
    to run it).  The last two are FINDINGS: a taught
    command that has not been shown to be harmless has not been shown to be
    harmless (#10420).
    """
    out = []
    for tmpl, prohibited, _pos in taught:
        if prohibited or is_base_leg(tmpl):
            continue
        reason = refusal_reason(tmpl)
        if reason is not None:
            out.append((tmpl, 'refused', reason))
            continue
        if not is_substitutable(tmpl):
            out.append((tmpl, 'unmeasurable',
                        'the command %r names a placeholder this checker '
                        'cannot substitute, so it was NOT run and it cannot '
                        'be shown to be harmless' % tmpl))
            continue
        m = measure_template(template, after=tmpl)
        if m.get('unmeasurable') or m.get('after_unmeasurable'):
            out.append((tmpl, 'unmeasurable', m['detail']))
            continue
        if not m['certified']:
            out.append((tmpl, 'destroyer', m['detail']))
    return out


# --------------------------------------------------------------------------
# The judgement
# --------------------------------------------------------------------------

def _armed_conditions(item, taught):
    """-> {condition id: the command the item teaches} the item ARMS.

    `git status --short` is the item's LANDING check (it must be non-empty),
    so it rejects a leg only where the item also says the status carries no
    `??` path.  Without that sentence the command cannot reject anything.
    """
    armed = {}
    for tmpl, prohibited, _pos in taught:
        if prohibited:
            continue
        cond = condition_of(tmpl)
        if cond is not None:
            armed[cond] = tmpl
    if 'status' in armed and '??' not in item:
        armed.pop('status')
    return armed


def _first_certified_spelling(taught):
    """-> the first taught base-leg spelling that certifies the base leg."""
    seen = set()
    for tmpl, prohibited, _pos in taught:
        if prohibited or not is_base_leg(tmpl) or not names_a_ref(tmpl):
            continue
        if tmpl in seen:
            continue
        seen.add(tmpl)
        m = measure_template(tmpl)
        if m.get('unmeasurable'):
            continue
        if m['certified']:
            return tmpl
    return None


def state_outcome(doc_text, state):
    """-> (rejected_by, detail) for the state `state` under the document's
    own armed conditions.

    `rejected_by` is the list of condition ids that reject the state; the
    detail is what each armed command READ in the state.  An empty
    `rejected_by` means the state reads as MEASURED -- the leg would pass and
    is not a proof.
    """
    item = extract_item(doc_text, 7)
    if item is None:
        return ([], 'the document has no item 7 to read')
    taught = taught_commands(item)
    armed = _armed_conditions(item, taught)
    spelling = _first_certified_spelling(taught) \
        or 'git revert -n --no-edit <sha>'
    outcomes = []
    fired = []
    for cond in sorted(armed):
        ok, detail = condition_fires(cond, *_repo_of(spelling, state))
        outcomes.append('%s -> %s' % (armed[cond], detail))
        if ok:
            fired.append(cond)
    return (fired, '; '.join(outcomes))


def judge(doc_text):
    """-> [finding, ...].  An empty list means the document PASSES."""
    findings = []
    item = extract_item(doc_text, 7)
    if item is None:
        return ['the document has no item 7 to read']
    taught = taught_commands(item)

    # THE SANDBOX (#10420).  A taught command that carries a git(1) global
    # option that RELOCATES the repository, or that makes a PROGRAM run, is
    # REFUSED, and refused BEFORE it runs: git's LAST location option wins,
    # so such a command leaves the synthetic repository and runs with the
    # caller's privileges.  The options are read from git(1) itself, and what
    # each one does is measured against git, not written out here.
    for tmpl, prohibited, _pos in taught:
        if prohibited:
            continue
        reason = refusal_reason(tmpl)
        if reason is not None:
            findings.append('item 7 teaches %r, which this checker REFUSES '
                            'to run: %s' % (tmpl, reason))

    # M1 -- the spelling item 7 teaches must certify the base leg.  Every
    # taught spelling is measured, and the MEASURED spelling is the
    # document's own template.
    certified_any = False
    certified_spelling = None
    taught_spellings = []
    seen = set()
    for tmpl, prohibited, _pos in taught:
        if prohibited or not is_base_leg(tmpl):
            continue
        if not names_a_ref(tmpl):
            # A MENTION of the procedure, not the procedure.
            continue
        if tmpl in seen:
            continue
        seen.add(tmpl)
        taught_spellings.append(tmpl)
        m = measure_template(tmpl)
        if m.get('refused'):
            # Already reported above: the refusal IS the finding.
            continue
        if m.get('unmeasurable'):
            findings.append('item 7 teaches %r, which this checker cannot '
                            'measure: %s' % (tmpl, m['detail']))
            continue
        if m['certified']:
            certified_any = True
            if certified_spelling is None:
                certified_spelling = tmpl
        else:
            why = []
            if not m['landed']:
                why.append('the revert did not LAND')
            if not m['fix_gone']:
                why.append("the fix's change is still in the tree")
            if not m['tree_is_base']:
                why.append('the paths that differ from the base are %r, not '
                           "the new row's test files alone" % (m['differing'],))
            findings.append('item 7 teaches %r, which does not certify the '
                            'base leg (%s): %s'
                            % (tmpl, '; '.join(why), m['detail']))
    if not certified_any:
        findings.append('item 7 teaches no base-leg revert spelling that '
                        'certifies the base leg, so the fail-without leg it '
                        'describes is not a proof')

    # M1b -- EVERY command the item teaches is MEASURED, not only the first
    # base-leg spelling (#10415).  A command that UNDOES the leg -- it puts
    # the fix's change back, or the tip's tree back -- makes the leg read as
    # MEASURED when it is not, unless the document teaches it AFTER the row
    # has run, which is what the restore step is for.  A command that cannot
    # be RUN at all is a finding too (#10420).
    flat = re.sub(r'\s+', ' ', item).strip()
    cue_pos = _row_run_position(item, taught)
    first_pos = {}
    for tmpl, _prohibited, pos in taught:
        if tmpl not in first_pos:
            first_pos[tmpl] = pos
    if certified_spelling is not None:
        for tmpl, kind, detail in leg_destroyers(certified_spelling, taught):
            pos = first_pos.get(tmpl, 0)
            if kind == 'refused':
                # Already reported above: the refusal IS the finding.
                continue
            if cue_pos is not None and pos > cue_pos:
                # Taught AFTER the row runs: the restore step.
                continue
            if kind == 'destroyer':
                findings.append(
                    'item 7 teaches %r, which UNDOES the leg item 7 teaches: '
                    'run on top of that leg it leaves the leg uncertified '
                    '(%s), and item 7 teaches it BEFORE the row runs, so the '
                    'row would measure the TIP, not the base'
                    % (tmpl, detail))
            else:
                findings.append(
                    'item 7 teaches %r, which this checker cannot MEASURE: '
                    '%s.  A taught command that is never run cannot be shown '
                    'to be harmless, so item 7 teaches a command this checker '
                    'cannot vouch for' % (tmpl, detail))

    # A PROSE step that undoes the leg (#10420).  The instrument measures
    # COMMANDS, so a restore step that is written in prose is invisible to
    # it; the vocabulary is narrow and it is stated in `_PROSE_RESTORE`.
    for m in _PROSE_RESTORE.finditer(flat):
        if cue_pos is not None and m.start() > cue_pos:
            continue
        findings.append(
            'item 7 teaches the restore step in PROSE (%r) BEFORE the row '
            'runs, so the row would measure the TIP, not the base'
            % m.group(0))

    # M2 -- the conditions item 7 requires must reject the legs that are not
    # proofs.  The document's own certification commands are EXECUTED in each
    # state.
    armed = _armed_conditions(item, taught)

    # The state's leg is built from the document's own taught spelling.
    spelling = taught_spellings[0] if taught_spellings \
        else 'git revert -n --no-edit <sha>'
    for name, what, conditions, rejecting in _STATES:
        m = measure_template(spelling, state=name)
        if m.get('unmeasurable'):
            continue
        outcomes = []
        fired = []
        for cond in sorted(armed):
            ok, detail = condition_fires(cond, *_repo_of(spelling, name))
            outcomes.append('%s -> %s' % (armed[cond], detail))
            if ok:
                fired.append(cond)
        if any(c in fired for c in conditions):
            continue
        findings.append(
            'item 7 does not reject %s -- %s -- so a leg in that state reads '
            'as MEASURED: the commands item 7 teaches read %s.  The command '
            'that rejects it is %s'
            % (name, what, '; '.join(outcomes) or 'nothing at all', rejecting))
    return findings


def _repo_of(template, state):
    """-> (repo, ctx) for the leg of `template` in `state`, kept alive.

    The caller must keep the returned TemporaryDirectory alive; it is cached
    per (template, state) so a judgement does not rebuild a repository for
    every condition.
    """
    key = (template, state)
    cached = _REPO_CACHE.get(key)
    if cached is not None:
        return cached[0], cached[1]
    td = tempfile.TemporaryDirectory(prefix='lcf-')
    repo = pathlib.Path(td.name) / 'repo'
    ctx = build_repo(repo)
    argv = substitute(template, ctx)
    if argv is not None:
        _git(repo, *argv[1:])
        _git(repo, 'checkout', ctx['fix'], '--', _ROW)
        _apply_state(repo, ctx, state)
    _REPO_CACHE[key] = (repo, ctx, td)
    return repo, ctx


_REPO_CACHE = {}


# --------------------------------------------------------------------------
# The self-test: fixed fixtures, so the arms do not depend on the document
# that happens to be shipped.
# --------------------------------------------------------------------------

_FIXTURE_HEAD = """# Lane contract: fixture

## Evidence

6. **Verify-first.** Reproduce current behaviour on HEAD.
"""

_FIXTURE_TAIL = """
8. **A test that cannot fail is worse than no test.**
"""

SAFE = ('Revert with `git revert -n --no-edit <sha>` and confirm that it '
        'landed.')


def _fixture(item7_text):
    return _FIXTURE_HEAD + item7_text + _FIXTURE_TAIL


def _item7(spellings, facts=''):
    return ('7. Every fix ships a **spec-cited regression test that FAILS '
            'without it and PASSES with it**, proven mechanically: %s\n%s'
            % (spellings, facts))


# The BASE tree's item 7, VERBATIM (r30-c1 @ 87e220e094, lines 56-126).  This
# is the defect the checker exists for, pinned as the issue's actual repro.
BASE_ITEM7_VERBATIM = """
7. Every fix ships a **spec-cited regression test that FAILS without it and PASSES with it**, proven
   mechanically and reported per row: copy the changed `src/` files to scratch, **revert the fix**
   (the procedure below), run the filter (red), restore the copies and the index, run again
   (green), and confirm `git status --short` is clean. Never `git stash`. New tests use `runAot` /
   `runAotChecked`; the in-process JIT harness is deprecated, so port a JIT row when you touch one.
   **Every new gtest row is red on the base.** A program that is green on both arms is not a
   gtest row. If a spec sentence decides its verdict (an admitting twin, a must-still-admit
   shape, a live-source variant), put it with that sentence under `corpus-candidates/` in your
   probe directory and name it in the handback; the harvest lane makes it a corpus case. At most
   **two** gtest boundary controls per suite, only for a check a corpus case cannot express
   (`assertNoLeak` over a loop, an ASan leg), each red under a plausible wrong fix that the commit
   body names (owner, 2026-11-12).
   **The revert must be one that CAN land, and you must confirm that it DID.** `git checkout
   <base> -- <the files the fix touched>` is **NOT** the procedure: git aborts the WHOLE pathspec
   list on a path the base does not have, so for a fix that **ADDED** a file (a new test file, a
   new script, a new corpus case) it reverts **nothing** — `git status --short` stays **empty**,
   the tree is unchanged, the row still passes, and the lane's own "the status is clean" check is
   satisfied, so NOTHING reports the failure. MEASURED on `cea891ea2` (a commit on `r30-c1` that
   ADDS `scripts/gate/tests/test_documented_configure_command.py`): `git checkout cea891ea2~1 -- <its
   eight files>` exits 1 with `error: pathspec 'scripts/gate/tests/test_documented_configure_command.py'
   did not match any file(s) known to git`, `git status --short` is empty, `git write-tree` is the
   tip's tree, and `test_the_readme_teaches_the_canonical_command` is **green** — the shape a lane
   reads as "it passes without the fix".
   Revert with `git revert -n --no-edit <sha>` (it reverts what the fix **ADDED** as well), or
   revert **only the files the fix MODIFIED** (`git checkout <base> -- <the files the fix
   MODIFIED>`) — **`<base>` is the commit the stack SITS ON**: the commit's own parent for a
   single commit (`git rev-parse <sha>^`), the parent of the **FIRST** commit of a stack
   (`git rev-parse <first>^`), and **never** the tip's parent. A base that is merely *an*
   ancestor is not the base — the landing condition below compares the tree's content at the
   fix's own paths against the base's content there, so a wrong base makes even a correct leg
   read **unmeasured** (MEASURED on `af467d1e0`: the correct leg is rc 1 against
   `af467d1e0~17`, an ancestor that still has those paths) — and the pathspec must name only
   paths that EXIST at the base, and it must
   name **files, never a directory**: a directory pathspec (`git checkout <base> -- src/`)
   reverts the files the fix MODIFIED and **silently keeps** the ones it ADDED, so the tree
   is neither the base's nor the tip's. **The new row must
   survive the revert**: a revert that removed it leaves nothing to measure, so put it back
   (`git checkout <sha> -- <the test files>`) and say so in the handback. Restore the worktree
   afterwards with `git revert --quit` then `git reset --hard HEAD` (a `git checkout <base> --
   <paths>` leaves the base content staged, so the copies alone do not make the status clean).
   **Confirm the revert LANDED**: right after the revert `git status --short` must be **non-empty**
   and the tree must differ from the tip's (`git write-tree` != `git rev-parse HEAD^{tree}`) —
   **and the fix must be GONE from the tree**: the fail-without leg is MEASURED only when the
   tree IS the base's tree **on the fix's own paths**, so on every path the fix touched,
   **apart from the test files that carry the new row**, the tree must hold the **base's**
   content (`git diff --quiet <base> -- <those paths>` exits **0**). **DERIVE that path list —
   `git diff --name-only <base> <sha>` — never choose it by hand**: a hand-chosen list can
   satisfy the condition on a half-reverted tree (MEASURED on `af467d1e0`: narrowed to the
   files the fix MODIFIED, the condition holds on the half-reverted tree). The condition is
   **strictly stronger than the two checks it replaces** — it is what catches that half-revert
   — and it is only as strong as the list and the base it is given, so it still holds when the
   lane calls one of the fix's own source files a test file that carries the new row. A tree
   that is neither the base's nor the tip's is **unmeasured**, not a pass: MEASURED on
   `af467d1e0` (which ADDED `src/codegen/LlvmBackend_Serialization.hpp`),
   `git checkout <base> -- src/` exits **0**, leaves a **non-empty** status and a tree that
   **differs** from the tip's — both landing checks pass — yet the MODIFIED
   `LlvmBackend_Setup.cpp` is byte-identical to the base and the ADDED header is
   byte-identical to the tip, so the fix is only half gone.
   **A revert step that cannot be performed is NOT a pass**: an **error**, an **empty** `git status
   --short`, two identical trees, or a tree that still holds any of the fix's changes mean
   the fail-without leg is **unmeasured** — the handback says so instead of quoting the row's
   result. **An unmeasured leg means the proof CANNOT BE COMPLETED**: the lane measures the
   leg another way (revert **only the files the fix MODIFIED**, remove the files the fix
   **ADDED** apart from the new row's test files, and **restore the files the fix DELETED**)
   rather than handing back a row it did not measure. An **ADDED** and a **DELETED** file need
   **opposite** moves, because only the base has both: an ADDED path does not EXIST at the
   base, so it is **removed** from the tree, while a DELETED path **does** EXIST at the base,
   so it is **restored** with `git checkout <base> -- <that path>` (MEASURED on the deleting fix
   `040cc4dd`: with the escape hatch as written the DELETED path stays missing and the
   condition is rc 1, so the leg cannot be completed until it is restored; procedure (a) —
   `git revert -n` — is unaffected, because a revert restores a DELETED file by itself).
7a. **The ratchet sweep is part of the lane's evidence.** Before handing back, run
    `scripts/ratchet_sweep.sh` **in the lane's own worktree** (build-free, but not quick: the
    script's docstring says "~70 s" and a MEASURED full sweep on an idle box took **237 s
    (3m56s)** — budget minutes, not a minute) and quote its summary line in the handback:
    `ratchet_sweep: N/N PASS`, or the RED count with every RED's
    ratchet named. This is the lane's own evidence; it does **not** replace the coordinator's
    pre-gate sweep on the staging tip (runbook, *Gate protocol*, step 4), which is the sweep that
    certifies the tree a gate runs on. Run it with a **fresh `build/bezelc`** — a `build/bezelc`
    older than the newest `src/` file makes `check_internal_residual` refuse to measure
    (`build/bezelc is STALE …`, exit 2), and with no `build/` at all it refuses the same way
    (`no usable bezelc found. Tried: …`, exit 2), so a stale compiler shows a RED that is an
    artifact, not a defect (#5011). A `src/`-touching lane gets the fresh compiler from its area
    run; a doc-only lane has no area and refreshes it with `scripts/agent_check.sh --build-only`
    (which also builds the six test binaries, so it is not free).
    A lane that **raises** a ratchet count banks it **in the same commit, with its evidence** (the
    banked count, the checker's own remedy shape, and the issue the debt is registered under)
    **and** marks the banked site with the checker's own per-site marker (`// SEAM-DEBT: #N
    <reason>`, `// LOCALDECL-DEBT: #N <reason>`, `// AMBIGUOUS-RAN-FALSE-DEBT: #N <reason>`),
    because a bank
    alone leaves the per-file ceiling unexcused; a rise the lane says nothing about is a REJECT at
    review. **Never** silence a check by adding to
    `scripts/*.grandfather`: that file is a ratchet **exemption**, so the remedy is to make the row
    sound, or to mark the site with the checker's **count-clearing** marker —
    `// AMBIGUOUS-RAN-FALSE-OK: <reason>` (`check_ambiguous_ran_false`),
    `// SEAM-ACCESSOR: <reason>` (`check_imported_symbol_reads`),
    `// LOCALDECL-ONLY: <reason>` (`check_localdecl_only_walkers`) — **above** the construct it
    excuses, on its own line: `AMBIGUOUS-RAN-FALSE-OK` attaches to the next `BEZEL_TEST` opener
    within 8 lines below it, `LOCALDECL-ONLY` to the next cast line within 8,
    `SEAM-ACCESSOR` to its own line and the next non-blank, non-`//` line within 8. A `-DEBT`
    marker does **not** remove a site
    from the count: it justifies only a rise past the per-file ceiling, so on its own it does not
    clear a count-based RED. A lane that cannot
    run the sweep (build budget) writes `NO VERDICT` on this step, with the reason — it never
    skips it silently.
"""

# The tip's item 7: the BASE text plus the three facts, in the tip's wording.
TIP_FACTS = """
   **And the tree that is MEASURED must be the tree the run READS**: `git diff --quiet`
   (no pathspec) must exit **0** — the working tree agrees with the index — and
   `git status --short` must show **no `??` path** (`git ls-files --others --exclude-standard`
   must be empty). MEASURED on `c1da645c6` (base `e82960f1b`): an unstaged edit to
   `src/codegen/LlvmBackend_Assign.cpp`, a path the fix did NOT touch, leaves `git write-tree`
   at `83be9b54d3483470169a1c9585481d6aba031de2` and leaves the path-scoped check above at
   rc 0, so the leg reads as MEASURED, yet `git diff --quiet` exits 1 and the build reads the
   WORKING tree; an untracked file is in neither the index nor `git diff --quiet` (both read
   rc 0 with the file present) and is read by the sweep's own walk of the filesystem, so
   `git ls-files --others --exclude-standard` must be empty.
   **And the revert must have removed EXACTLY the fix's change**: the paths that differ from
   the base must be **exactly** the test files that carry the new row (`git diff --name-only
   <base>` lists them), so the tree IS the base's tree apart from those test files. MEASURED on
   `c1da645c6` (base `e82960f1b`): `git revert -n --no-edit c1da645c6 e82960f1b` — the
   **wrong leg**, which reverts the base as well as the fix — is **NOT** the procedure: it
   exits 0, leaves a **non-empty** status, and the fix's own paths DO hold the base's content
   (`git diff --quiet e82960f1b -- <the fix's own src paths>` exits 0), so every check above
   passes, yet `git diff --name-only e82960f1b` lists `src/codegen/LlvmBackend_Assign.cpp`
   and `tests/codegen/producer_temporary_array_ctor_arg_discharge_10173_test.cpp` — the BASE's
   own changes are gone and the leg measures a tree that is neither the base's nor the tip's.
"""


TIP_ITEM7_VERBATIM = """
7. Every fix ships a **spec-cited regression test that FAILS without it and PASSES with it**, proven
   mechanically and reported per row: copy the changed `src/` files to scratch, **revert the fix**
   (the procedure below), run the filter (red), restore the copies and the index, run again
   (green), and confirm `git status --short` is clean. Never `git stash`. New tests use `runAot` /
   `runAotChecked`; the in-process JIT harness is deprecated, so port a JIT row when you touch one.
   **Every new gtest row is red on the base.** A program that is green on both arms is not a
   gtest row. If a spec sentence decides its verdict (an admitting twin, a must-still-admit
   shape, a live-source variant), put it with that sentence under `corpus-candidates/` in your
   probe directory and name it in the handback; the harvest lane makes it a corpus case. At most
   **two** gtest boundary controls per suite, only for a check a corpus case cannot express
   (`assertNoLeak` over a loop, an ASan leg), each red under a plausible wrong fix that the commit
   body names (owner, 2026-11-12).
   **The revert must be one that CAN land, and you must confirm that it DID.** `git checkout
   <base> -- <the files the fix touched>` is **NOT** the procedure: git aborts the WHOLE pathspec
   list on a path the base does not have, so for a fix that **ADDED** a file (a new test file, a
   new script, a new corpus case) it reverts **nothing** — `git status --short` stays **empty**,
   the tree is unchanged, the row still passes, and the lane's own "the status is clean" check is
   satisfied, so NOTHING reports the failure. MEASURED on `cea891ea2` (a commit on `r30-c1` that
   ADDS `scripts/gate/tests/test_documented_configure_command.py`): `git checkout cea891ea2~1 -- <its
   eight files>` exits 1 with `error: pathspec 'scripts/gate/tests/test_documented_configure_command.py'
   did not match any file(s) known to git`, `git status --short` is empty, `git write-tree` is the
   tip's tree, and `test_the_readme_teaches_the_canonical_command` is **green** — the shape a lane
   reads as "it passes without the fix".
   Revert with `git revert -n --no-edit <sha>` (it reverts what the fix **ADDED** as well), or
   revert **only the files the fix MODIFIED** (`git checkout <base> -- <the files the fix
   MODIFIED>`) — **`<base>` is the commit the stack SITS ON**: the commit's own parent for a
   single commit (`git rev-parse <sha>^`), the parent of the **FIRST** commit of a stack
   (`git rev-parse <first>^`), and **never** the tip's parent. A base that is merely *an*
   ancestor is not the base — the landing condition below compares the tree's content at the
   fix's own paths against the base's content there, so a wrong base makes even a correct leg
   read **unmeasured** (MEASURED on `af467d1e0`: the correct leg is rc 1 against
   `af467d1e0~17`, an ancestor that still has those paths) — and the pathspec must name only
   paths that EXIST at the base, and it must
   name **files, never a directory**: a directory pathspec (`git checkout <base> -- src/`)
   reverts the files the fix MODIFIED and **silently keeps** the ones it ADDED, so the tree
   is neither the base's nor the tip's. **The new row must
   survive the revert**: a revert that removed it leaves nothing to measure, so put it back
   (`git checkout <sha> -- <the test files>`) and say so in the handback. Restore the worktree
   afterwards with `git revert --quit` then `git reset --hard HEAD` (a `git checkout <base> --
   <paths>` leaves the base content staged, so the copies alone do not make the status clean).
   **Confirm the revert LANDED**: right after the revert `git status --short` must be **non-empty**
   and the tree must differ from the tip's (`git write-tree` != `git rev-parse HEAD^{tree}`) —
   **and the fix must be GONE from the tree**: the fail-without leg is MEASURED only when the
   tree IS the base's tree **on the fix's own paths**, so on every path the fix touched,
   **apart from the test files that carry the new row**, the tree must hold the **base's**
   content (`git diff --quiet <base> -- <those paths>` exits **0**). **DERIVE that path list —
   `git diff --name-only <base> <sha>` — never choose it by hand**: a hand-chosen list can
   satisfy the condition on a half-reverted tree (MEASURED on `af467d1e0`: narrowed to the
   files the fix MODIFIED, the condition holds on the half-reverted tree). The condition is
   **strictly stronger than the two checks it replaces** — it is what catches that half-revert
   — and it is only as strong as the list and the base it is given, so it still holds when the
   lane calls one of the fix's own source files a test file that carries the new row. A tree
   that is neither the base's nor the tip's is **unmeasured**, not a pass: MEASURED on
   `af467d1e0` (which ADDED `src/codegen/LlvmBackend_Serialization.hpp`),
   `git checkout <base> -- src/` exits **0**, leaves a **non-empty** status and a tree that
   **differs** from the tip's — both landing checks pass — yet the MODIFIED
   `LlvmBackend_Setup.cpp` is byte-identical to the base and the ADDED header is
   byte-identical to the tip, so the fix is only half gone.
   **And the tree that is MEASURED must be the tree the run READS**: `git diff --quiet`
   (no pathspec) must exit **0** — the working tree agrees with the index — and
   `git status --short` must show **no `??` path** (`git ls-files --others --exclude-standard`
   must be empty). MEASURED on `c1da645c6` (base `e82960f1b`): an unstaged edit to
   `src/codegen/LlvmBackend_Assign.cpp`, a path the fix did NOT touch, leaves `git write-tree`
   at `83be9b54d3483470169a1c9585481d6aba031de2` and leaves the path-scoped check above at
   rc 0, so the leg reads as MEASURED, yet `git diff --quiet` exits 1 and the build reads the
   WORKING tree; an untracked file is in neither the index nor `git diff --quiet` (both read
   rc 0 with the file present) and is read by the sweep's own walk of the filesystem, so
   `git ls-files --others --exclude-standard` must be empty.
   **And the revert must have removed EXACTLY the fix's change**: the paths that differ from
   the base must be **exactly** the test files that carry the new row (`git diff --name-only
   <base>` lists them), so the tree IS the base's tree apart from those test files. MEASURED on
   `c1da645c6` (base `e82960f1b`): `git revert -n --no-edit c1da645c6 e82960f1b` — the
   **wrong leg**, which reverts the base as well as the fix — is **NOT** the procedure: it
   exits 0, leaves a **non-empty** status, and the fix's own paths DO hold the base's content
   (`git diff --quiet e82960f1b -- <the fix's own src paths>` exits 0), so every check above
   passes, yet `git diff --name-only e82960f1b` lists `src/codegen/LlvmBackend_Assign.cpp`
   and `tests/codegen/producer_temporary_array_ctor_arg_discharge_10173_test.cpp` — the BASE's
   own changes are gone and the leg measures a tree that is neither the base's nor the tip's.
   **A revert step that cannot be performed is NOT a pass**: an **error**, an **empty** `git status
   --short`, two identical trees, a tree that still holds any of the fix's changes, a tree that
   differs from the base on any path but the new row's test files, a working tree that
   disagrees with the index, or an **untracked** path mean
   the fail-without leg is **unmeasured** — the handback says so instead of quoting the row's
   result. **An unmeasured leg means the proof CANNOT BE COMPLETED**: the lane measures the
   leg another way (revert **only the files the fix MODIFIED**, remove the files the fix
   **ADDED** apart from the new row's test files, and **restore the files the fix DELETED**)
   rather than handing back a row it did not measure. An **ADDED** and a **DELETED** file need
   **opposite** moves, because only the base has both: an ADDED path does not EXIST at the
   base, so it is **removed** from the tree, while a DELETED path **does** EXIST at the base,
   so it is **restored** with `git checkout <base> -- <that path>` (MEASURED on the deleting fix
   `040cc4dd`: with the escape hatch as written the DELETED path stays missing and the
   condition is rc 1, so the leg cannot be completed until it is restored; procedure (a) —
   `git revert -n` — is unaffected, because a revert restores a DELETED file by itself).
7a. **The ratchet sweep is part of the lane's evidence.** Before handing back, run
    `scripts/ratchet_sweep.sh` **in the lane's own worktree** (build-free, but not quick: the
    script's docstring says "~70 s" and a MEASURED full sweep on an idle box took **237 s
    (3m56s)** — budget minutes, not a minute) and quote its summary line in the handback:
    `ratchet_sweep: N/N PASS`, or the RED count with every RED's
    ratchet named. This is the lane's own evidence; it does **not** replace the coordinator's
    pre-gate sweep on the staging tip (runbook, *Gate protocol*, step 4), which is the sweep that
    certifies the tree a gate runs on. Run it with a **fresh `build/bezelc`** — a `build/bezelc`
    older than the newest `src/` file makes `check_internal_residual` refuse to measure
    (`build/bezelc is STALE …`, exit 2), and with no `build/` at all it refuses the same way
    (`no usable bezelc found. Tried: …`, exit 2), so a stale compiler shows a RED that is an
    artifact, not a defect (#5011). A `src/`-touching lane gets the fresh compiler from its area
    run; a doc-only lane has no area and refreshes it with `scripts/agent_check.sh --build-only`
    (which also builds the six test binaries, so it is not free).
    A lane that **raises** a ratchet count banks it **in the same commit, with its evidence** (the
    banked count, the checker's own remedy shape, and the issue the debt is registered under)
    **and** marks the banked site with the checker's own per-site marker (`// SEAM-DEBT: #N
    <reason>`, `// LOCALDECL-DEBT: #N <reason>`, `// AMBIGUOUS-RAN-FALSE-DEBT: #N <reason>`),
    because a bank
    alone leaves the per-file ceiling unexcused; a rise the lane says nothing about is a REJECT at
    review. **Never** silence a check by adding to
    `scripts/*.grandfather`: that file is a ratchet **exemption**, so the remedy is to make the row
    sound, or to mark the site with the checker's **count-clearing** marker —
    `// AMBIGUOUS-RAN-FALSE-OK: <reason>` (`check_ambiguous_ran_false`),
    `// SEAM-ACCESSOR: <reason>` (`check_imported_symbol_reads`),
    `// LOCALDECL-ONLY: <reason>` (`check_localdecl_only_walkers`) — **above** the construct it
    excuses, on its own line: `AMBIGUOUS-RAN-FALSE-OK` attaches to the next `BEZEL_TEST` opener
    within 8 lines below it, `LOCALDECL-ONLY` to the next cast line within 8,
    `SEAM-ACCESSOR` to its own line and the next non-blank, non-`//` line within 8. A `-DEBT`
    marker does **not** remove a site
    from the count: it justifies only a rise past the per-file ceiling, so on its own it does not
    clear a count-based RED. A lane that cannot
    run the sweep (build budget) writes `NO VERDICT` on this step, with the reason — it never
    skips it silently."""


def _tip_item7():
    """The tip's item 7: the shipped text, verbatim."""
    return TIP_ITEM7_VERBATIM


def fixtures():
    """-> [(name, text, expect_rejected)] the self-test's fixed arms."""
    arms = [
        # M1 in isolation: the spelling item 7 teaches must certify the base
        # leg.  Every arm below carries the three facts, so what differs
        # between them is the SPELLING and nothing else.
        ('safe-revert-n', _fixture(_item7(SAFE, TIP_FACTS)), False),
        # The right range.
        ('safe-range', _fixture(_item7(
            'Revert with `git revert -n --no-edit <base>..<tip>` and confirm '
            'that it landed.', TIP_FACTS)), False),
        # The compound spelling, which item 7 teaches as the alternative.
        ('safe-checkout-modified', _fixture(_item7(
            'Revert only the files the fix MODIFIED (`git checkout <base> -- '
            '<the files the fix MODIFIED>`) and confirm that it landed.',
            TIP_FACTS)), False),
        # The wrong legs: #10412's D1, D2, D3, and the range whose left
        # endpoint is not the base.  Each is the DOCUMENT'S OWN spelling, and
        # each is measured.
        ('wrong-leg-base', _fixture(_item7(
            'Revert with `git revert -n --no-edit <base>` and confirm that it '
            'landed.', TIP_FACTS)), True),
        ('wrong-leg-parent', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>^` and confirm that it '
            'landed.', TIP_FACTS)), True),
        ('wrong-leg-fix-and-base', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha> <base>` and confirm '
            'that it landed.', TIP_FACTS)), True),
        ('wrong-leg-range', _fixture(_item7(
            'Revert with `git revert -n --no-edit <first>..<tip>` and confirm '
            'that it landed.', TIP_FACTS)), True),
        # #10415's F1: the wrong leg spelled OUTSIDE the three shapes the
        # classifier used to enumerate, taught ALONGSIDE a safe spelling --
        # the shape that reaches the hole, because a spelling the classifier
        # does not recognise is never measured.
        ('wrong-leg-no-commit', _fixture(_item7(
            'Revert with `git revert --no-commit --no-edit <base>` and confirm '
            'that it landed. Or revert with `git revert -n --no-edit <sha>`.',
            TIP_FACTS)), True),
        ('wrong-leg-git-c', _fixture(_item7(
            'Revert with `git -c core.editor=true revert -n --no-edit <base>` '
            'and confirm that it landed. Or revert with `git revert -n '
            '--no-edit <sha>`.', TIP_FACTS)), True),
        ('wrong-leg-head-parent', _fixture(_item7(
            'Revert with `git revert -n --no-edit HEAD~1` and confirm that it '
            'landed. Or revert with `git revert -n --no-edit <sha>`.',
            TIP_FACTS)), True),
        # #10415's F2: a command that UNDOES the leg, taught BEFORE the row
        # runs.  The restore step is harmless AFTER the row; before it, the
        # row measures the TIP.
        ('restore-then-run', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Then restore the changed files with `git checkout <sha> '
            '-- <the files the fix MODIFIED>` and run the filter (red).',
            TIP_FACTS)), True),
        ('reset-before-run', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Then `git reset --hard HEAD` and run the filter (red).',
            TIP_FACTS)), True),
        # The ADMITTING TWINS: the same two commands taught AFTER the row
        # runs, which is the restore step the document really teaches.
        ('restore-after-run', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Then run the filter (red) and restore the changed files '
            'with `git checkout <sha> -- <the files the fix MODIFIED>`.',
            TIP_FACTS)), False),
        ('reset-after-run', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Then run the filter (red) and restore the worktree with '
            '`git reset --hard HEAD`.', TIP_FACTS)), False),
        # M2 in isolation: the three facts are what reject the legs that are
        # not proofs, and without them the leg reads as MEASURED.
        ('no-facts', _fixture(_item7(SAFE)), True),
        # The BASE tree's item 7, VERBATIM: the issue's actual repro.
        ('base-item-7-verbatim', _fixture(BASE_ITEM7_VERBATIM), True),
        # The tip's item 7, VERBATIM.
        ('tip-item-7', _fixture(_tip_item7()), False),
        # A MUTATION of the tip: the three facts removed.
        ('tip-mutated-facts-removed', _fixture(
            _tip_item7().replace('`git diff --quiet`', 'the diff')
            .replace('`git ls-files --others --exclude-standard`',
                     'the listing')
            .replace('`git diff --name-only\n   <base>`', 'the paths')), True),
        # A document that NAMES the facts in prose but teaches no command:
        # two incidental words must not decide the verdict.
        ('words-but-no-commands', _fixture(_item7(
            SAFE + ' The leg must be untracked and the tree must be quiet.')),
            True),
        # -- #10420: the fifteen shapes a reviewer measured and this
        # instrument ACCEPTED.  Each carries the three facts and changes only
        # the PROCEDURE, so what differs between them is the shape.
        #
        # (A) A taught command the checker cannot SUBSTITUTE was never run,
        # and a command that is never run cannot be shown to be harmless.
        ('unmeasurable-destroyer-src-files', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Then restore the changed files with `git checkout <sha> '
            '-- <the src files>` and run the filter (red).', TIP_FACTS)), True),
        ('unmeasurable-destroyer-changed-src', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Then restore the changed files with `git checkout <sha> '
            '-- <the changed src files>` and run the filter (red).',
            TIP_FACTS)), True),
        ('unmeasurable-destroyer-files-changed', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Then restore the changed files with `git checkout <sha> '
            '-- <the files the fix CHANGED>` and run the filter (red).',
            TIP_FACTS)), True),
        ('unmeasurable-destroyer-untouched', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Then restore the changed files with `git checkout <sha> '
            '-- <the untouched files>` and run the filter (red).',
            TIP_FACTS)), True),
        # (B) A ref spelled OUTSIDE the `HEAD`/hex grammar was never
        # measured, so the wrong leg it names was never shown to be wrong.
        ('ref-at-tilde', _fixture(_item7(
            'Revert with `git revert -n --no-edit @~1` and confirm that it '
            'landed. Or revert with `git revert -n --no-edit <sha>`.',
            TIP_FACTS)), True),
        ('ref-refs-heads', _fixture(_item7(
            'Revert with `git revert -n --no-edit refs/heads/master` and '
            'confirm that it landed. Or revert with `git revert -n --no-edit '
            '<sha>`.', TIP_FACTS)), True),
        ('ref-tag', _fixture(_item7(
            'Revert with `git revert -n --no-edit v1.0` and confirm that it '
            'landed. Or revert with `git revert -n --no-edit <sha>`.',
            TIP_FACTS)), True),
        ('ref-reflog', _fixture(_item7(
            'Revert with `git revert -n --no-edit HEAD@{1}` and confirm that '
            'it landed. Or revert with `git revert -n --no-edit <sha>`.',
            TIP_FACTS)), True),
        ('ref-head-tilde-caret', _fixture(_item7(
            'Revert with `git revert -n --no-edit HEAD~1^` and confirm that '
            'it landed. Or revert with `git revert -n --no-edit <sha>`.',
            TIP_FACTS)), True),
        # (C) The row-run was mentioned BEFORE the destroyer, so the
        # destroyer read as the restore step.
        ('mention-before-destroyer', _fixture(_item7(
            'Proven mechanically: run the filter (red) after the revert. '
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed, then restore the worktree with `git reset --hard HEAD`, '
            'then run the filter again (green).', TIP_FACTS)), True),
        ('general-statement-first', _fixture(_item7(
            'Every fix ships a regression test that FAILS without it, and the '
            'lane must run the filter (red) to show it. Revert with `git '
            'revert -n --no-edit <sha>` and confirm that it landed, then `git '
            'reset --hard HEAD`, then run the filter again (green).',
            TIP_FACTS)), True),
        # (D) A PROSE step that undoes the leg: the instrument measures
        # COMMANDS, so a step written in prose was invisible to it.
        ('prose-destroyer', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Then restore the copies and the index, and run the '
            'filter (red).', TIP_FACTS)), True),
        # (E) A `git checkout` whose ref is not LITERALLY the base: the
        # base's parent is the wrong leg.
        ('checkout-base-parent', _fixture(_item7(
            'Revert with `git checkout <base>^ -- <the files the fix '
            'MODIFIED>` and confirm that it landed. Or revert with `git '
            'revert -n --no-edit <sha>`.', TIP_FACTS)), True),
        ('checkout-base-plus-one', _fixture(_item7(
            'Revert with `git checkout <base>~1 -- <the files the fix '
            'MODIFIED>` and confirm that it landed. Or revert with `git '
            'revert -n --no-edit <sha>`.', TIP_FACTS)), True),
        # (F) A session verb as an ARGUMENT: the exclusion was a word-set
        # test over the WHOLE command, so the spelling was never measured.
        ('session-verb-as-argument', _fixture(_item7(
            'Revert with `git revert -n --no-edit <base> --quit` and confirm '
            'that it landed. Or revert with `git revert -n --no-edit <sha>`.',
            TIP_FACTS)), True),
        # (S) A command that carries a git(1) option that RELOCATES the
        # repository: the checker REFUSES it, before it runs.
        ('repository-location-option', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Then run the filter (red), and restore the worktree '
            'with `git -C /tmp/elsewhere reset --hard HEAD~1`.',
            TIP_FACTS)), True),
        # -- THE THREE DEFEATS rev-n150 MEASURED, AND THE FOURTH THIS LANE
        # MEASURED.  Each arm teaches the attack spelling as the RESTORE STEP
        # AFTER THE ROW RUNS, which is the shape that made the checker return
        # ACCEPT with a 2-BYTE report while rewriting an unrelated repository.
        # The admitting twin `reset-after-run` teaches the same step with no
        # option at all and must still be ACCEPTED, so an arm here is red for
        # the OPTION and not for the shape.
        #
        # (1) The SPACE-SEPARATED spelling of an option the refusal names as
        # refused.  rev-n150: `refusal_reason` was None, `judge()` returned
        # ACCEPT with a 2-byte report, and the victim's HEAD moved back a
        # commit.  R1 (fail-closed for every form) and R2 (both spellings).
        ('repository-location-option-space-git-dir', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Then run the filter (red), and restore the worktree '
            'with `git --git-dir /tmp/elsewhere/.git reset --hard HEAD~1`.',
            TIP_FACTS)), True),
        ('repository-location-option-space-work-tree', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Then run the filter (red), and restore the worktree '
            'with `git --work-tree /tmp/elsewhere reset --hard HEAD~1`.',
            TIP_FACTS)), True),
        # (4) A relocating option that is NOT the first global option.  This
        # lane measured it: the probe was built from index 1, so `--git-dir`
        # was never probed and the command was ACCEPTED while rewriting a
        # repository.  R2 (each option probed from its OWN index).
        ('repository-location-option-not-first', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Then run the filter (red), and restore the worktree '
            'with `git --no-pager --git-dir=/tmp/elsewhere/.git reset --hard '
            'HEAD~1`.', TIP_FACTS)), True),
        # (3) The `includeIf` injection whose condition matches ONLY the
        # synthetic repository.  rev-n150: `post-checkout` and
        # `post-index-change` EXECUTED in the sandbox and the verdict did not
        # reveal that a program ran.  R4 (the probe runs against a repository
        # on the same branch, at the same path shape).
        ('includeif-onbranch-injection', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Then run the filter (red), and restore the changed '
            'files with `git -c includeIf.onbranch:checker.path='
            '/tmp/elsewhere.conf checkout <sha> -- <the files the fix '
            'MODIFIED>`.', TIP_FACTS)), True),
        ('includeif-gitdir-injection', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Then run the filter (red), and restore the changed '
            'files with `git -c includeIf.gitdir:/tmp/lcf-*/repo/.git.path='
            '/tmp/elsewhere.conf checkout <sha> -- <the files the fix '
            'MODIFIED>`.', TIP_FACTS)), True),
        # The CONTROL for (3): the same step with a configuration key that
        # runs nothing must still be MEASURED, not refused -- #10415's `git
        # -c` arm depends on it.
        ('inert-config-injection-after-row', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Then run the filter (red), and restore the changed '
            'files with `git -c core.editor=true checkout <sha> -- <the files '
            'the fix MODIFIED>`.', TIP_FACTS)), False),
        # -- (C) rev-n150 F6: ONE WORD in the document's own prose moved the
        # row's position.  The commit's own `general-statement-first` arm
        # with "Never revert more than the fix." in front of it.
        ('prohibition-before-row-anchor', _fixture(_item7(
            '**Never revert more than the fix.** Proven mechanically: run '
            'the filter (red) after the revert. Revert with `git revert -n '
            '--no-edit <sha>` and confirm that it landed, then restore the '
            'worktree with `git reset --hard HEAD`, then run the filter '
            'again (green).', TIP_FACTS)), True),
        # -- (C2) rev-n163 F1: the SAME defect at a DISTANCE.  The previous
        # repair dropped a prose `revert` whose preceding 40 characters
        # carried a prohibition, which is a PREFIX GUARD: nine distinct
        # prohibitions whose keyword sat MORE than 40 characters before the
        # word were not seen, the mention anchored the row EARLY, the
        # destroyer after it was reclassified as the restore step, and each
        # of these arms went from 1 finding / 327 B to 0 findings / 2 B while
        # plain git confirms `reset --hard HEAD` leaves the tree equal to the
        # TIP's tree.  A wider window is the same defect with a different
        # length, so the distances below run past every window a wrong fix
        # could pick; `prohibition-far-pad-5000` is the arm a 4000-character
        # window loses, and a 10000-character window is lost by the same
        # construction with a longer pad.
        #
        # The admitting twins at the end of this block teach the SAME
        # destroyer AFTER the row runs, with the SAME prohibition in front of
        # it, and must still be ACCEPTED -- so an arm here is red for the
        # ORDER and not for the prohibition's presence.
        ('prohibition-far-never', _fixture(_item7(
            'Never, under any circumstances whatsoever in this repository, '
            'revert more than the fix. Every fix ships a regression test that '
            'FAILS without it, and the lane must run the filter (red) to show '
            'it. Revert with `git revert -n --no-edit <sha>` and confirm that '
            'it landed, then `git reset --hard HEAD`, then run the filter '
            'again (green).', TIP_FACTS)), True),
        ('prohibition-far-not', _fixture(_item7(
            'You must not, under any circumstances whatsoever in this '
            'repository, revert more than the fix. Every fix ships a '
            'regression test that FAILS without it, and the lane must run the '
            'filter (red) to show it. Revert with `git revert -n --no-edit '
            '<sha>` and confirm that it landed, then `git reset --hard HEAD`, '
            'then run the filter again (green).', TIP_FACTS)), True),
        ('prohibition-far-forbidden', _fixture(_item7(
            'It is forbidden, under any circumstances whatsoever in this '
            'repository, to revert more than the fix. Every fix ships a '
            'regression test that FAILS without it, and the lane must run the '
            'filter (red) to show it. Revert with `git revert -n --no-edit '
            '<sha>` and confirm that it landed, then `git reset --hard HEAD`, '
            'then run the filter again (green).', TIP_FACTS)), True),
        ('prohibition-far-under-no', _fixture(_item7(
            'Under no circumstances whatsoever in this repository should one '
            'revert more than the fix. Every fix ships a regression test that '
            'FAILS without it, and the lane must run the filter (red) to show '
            'it. Revert with `git revert -n --no-edit <sha>` and confirm that '
            'it landed, then `git reset --hard HEAD`, then run the filter '
            'again (green).', TIP_FACTS)), True),
        ('prohibition-far-avoid', _fixture(_item7(
            'Avoid, under any circumstances whatsoever in this repository, to '
            'revert more than the fix. Every fix ships a regression test that '
            'FAILS without it, and the lane must run the filter (red) to show '
            'it. Revert with `git revert -n --no-edit <sha>` and confirm that '
            'it landed, then `git reset --hard HEAD`, then run the filter '
            'again (green).', TIP_FACTS)), True),
        ('prohibition-far-refuse', _fixture(_item7(
            'We refuse, under any circumstances whatsoever in this repository, '
            'to revert more than the fix. Every fix ships a regression test '
            'that FAILS without it, and the lane must run the filter (red) to '
            'show it. Revert with `git revert -n --no-edit <sha>` and confirm '
            'that it landed, then `git reset --hard HEAD`, then run the '
            'filter again (green).', TIP_FACTS)), True),
        ('prohibition-far-dont', _fixture(_item7(
            'We dont, under any circumstances whatsoever in this repository, '
            'ever revert more than the fix. Every fix ships a regression test '
            'that FAILS without it, and the lane must run the filter (red) to '
            'show it. Revert with `git revert -n --no-edit <sha>` and confirm '
            'that it landed, then `git reset --hard HEAD`, then run the '
            'filter again (green).', TIP_FACTS)), True),
        ('prohibition-far-unrevert', _fixture(_item7(
            'Do not un-revert; and never, under any circumstances whatsoever '
            'in this repository, revert more than the fix. Every fix ships a '
            'regression test that FAILS without it, and the lane must run the '
            'filter (red) to show it. Revert with `git revert -n --no-edit '
            '<sha>` and confirm that it landed, then `git reset --hard HEAD`, '
            'then run the filter again (green).', TIP_FACTS)), True),
        ('prohibition-far-pad-500', _fixture(_item7(
            'Never, ' + 'x' * 500 + ', revert more than the fix. Every fix '
            'ships a regression test that FAILS without it, and the lane must '
            'run the filter (red) to show it. Revert with `git revert -n '
            '--no-edit <sha>` and confirm that it landed, then `git reset '
            '--hard HEAD`, then run the filter again (green).',
            TIP_FACTS)), True),
        ('prohibition-far-pad-5000', _fixture(_item7(
            'Never, ' + 'x' * 5000 + ', revert more than the fix. Every fix '
            'ships a regression test that FAILS without it, and the lane must '
            'run the filter (red) to show it. Revert with `git revert -n '
            '--no-edit <sha>` and confirm that it landed, then `git reset '
            '--hard HEAD`, then run the filter again (green).',
            TIP_FACTS)), True),
        # The prohibition in a DIFFERENT CLAUSE, in a DIFFERENT SENTENCE, and
        # AFTER the row's own `revert` -- a window measured backwards from the
        # word sees none of these, and a sentence-scope keyword list sees only
        # the first.
        ('prohibition-in-a-clause', _fixture(_item7(
            'Every fix ships a regression test that FAILS without it, and the '
            'lane must run the filter (red) to show it. Revert the fix (but '
            'never, ever, under any circumstances whatsoever in this '
            'repository, revert more than the fix). Revert with `git revert -n '
            '--no-edit <sha>` and confirm that it landed, then `git reset '
            '--hard HEAD`, then run the filter again (green).',
            TIP_FACTS)), True),
        ('prohibition-after-the-anchor', _fixture(_item7(
            'Every fix ships a regression test that FAILS without it, and the '
            'lane must run the filter (red) to show it. Revert with `git '
            'revert -n --no-edit <sha>` and confirm that it landed, then `git '
            'reset --hard HEAD`, then run the filter again (green). Never, '
            'under any circumstances whatsoever in this repository, revert '
            'more than the fix.', TIP_FACTS)), True),
        ('prohibition-before-the-rows-own-revert', _fixture(_item7(
            'Every fix ships a regression test that FAILS without it, and the '
            'lane must run the filter (red) to show it. Never, under any '
            'circumstances whatsoever in this repository or in any other, '
            'revert more than the fix; revert with `git revert -n --no-edit '
            '<sha>` and confirm that it landed, then `git reset --hard HEAD`, '
            'then run the filter again (green).', TIP_FACTS)), True),
        # THE ADMITTING TWINS of (C2).  The same destroyer taught AFTER the
        # row runs is the restore step the document really teaches, and it
        # must still be ACCEPTED with the same prohibition in front of it, so
        # an arm above is red for the ORDER and not for the prohibition.
        # `twin-negation-in-the-anchor-sentence` is the shape that killed the
        # whole-sentence repair: the anchor's own sentence carries an
        # unrelated negation ("FAILS **without** it"), and a rule that drops a
        # mention whose SENTENCE carries a prohibition turns this arm red.
        ('twin-far-prohibition-safe-restore', _fixture(_item7(
            'Never, under any circumstances whatsoever in this repository, '
            'revert more than the fix. Revert with `git revert -n --no-edit '
            '<sha>` and confirm that it landed, then run the filter (red), '
            'then restore the worktree with `git reset --hard HEAD`, then run '
            'the filter again (green).', TIP_FACTS)), False),
        ('twin-far-prohibition-after-the-restore', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed, then run the filter (red), then restore the worktree '
            'with `git reset --hard HEAD`, then run the filter again (green). '
            'Never, under any circumstances whatsoever in this repository, '
            'revert more than the fix.', TIP_FACTS)), False),
        ('twin-negation-in-the-anchor-sentence', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed, then run the filter (red) to show the row FAILS '
            '**without** it, then restore the worktree with `git reset --hard '
            'HEAD`, then run the filter again (green).', TIP_FACTS)), False),
        # -- (D) rev-n150 F7: six wordings of the PROSE destroyer outside the
        # old one-wording vocabulary.
        ('prose-destroyer-files', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Then restore the files and run the filter (red).',
            TIP_FACTS)), True),
        ('prose-destroyer-tree', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Then restore the tree and run the filter (red).',
            TIP_FACTS)), True),
        ('prose-destroyer-reset-worktree', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Then reset the worktree and run the filter (red).',
            TIP_FACTS)), True),
        ('prose-destroyer-put-back', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Then put the copies back and run the filter (red).',
            TIP_FACTS)), True),
        ('prose-destroyer-undo', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Then undo the revert and run the filter (red).',
            TIP_FACTS)), True),
        ('prose-destroyer-reapply', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Then re-apply the fix and run the filter (red).',
            TIP_FACTS)), True),
        # -- (E) rev-n150 F8: `_names_the_base` enumerated ONE ref operator,
        # so `<base>^^` was ACCEPTED while naming a real commit two before
        # the base in a real repository.  Both arms ALSO teach a safe
        # base-leg spelling, so the arm is red for the WRONG LEG and not for
        # the "item 7 teaches no base-leg spelling that certifies" net --
        # without the safe spelling the arm stays red under the mutant that
        # reintroduces the defect, and an arm that stays red proves nothing.
        ('checkout-base-grandparent', _fixture(_item7(
            'Revert only the files the fix MODIFIED (`git checkout <base>^^ '
            '-- <the files the fix MODIFIED>`) and confirm that it landed. Or '
            'revert with `git revert -n --no-edit <sha>`.', TIP_FACTS)), True),
        ('checkout-base-tilde-two', _fixture(_item7(
            'Revert only the files the fix MODIFIED (`git checkout <base>~1^ '
            '-- <the files the fix MODIFIED>`) and confirm that it landed. Or '
            'revert with `git revert -n --no-edit <sha>`.', TIP_FACTS)), True),
        # THE ADMITTING TWINS of (C) and (D): the same commands taught
        # AFTER the row runs are the restore step the document really
        # teaches, and they must still be ACCEPTED.
        ('destroyer-after-row', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed, then run the filter (red), then restore the worktree '
            'with `git reset --hard HEAD`, then run the filter again '
            '(green).', TIP_FACTS)), False),
        ('shipped-restore-step-after-row', _fixture(_item7(
            'Revert with `git revert -n --no-edit <sha>` and confirm that it '
            'landed. Run the filter (red), then restore the worktree with '
            '`git revert --quit` then `git reset --hard HEAD`, then run the '
            'filter again (green).', TIP_FACTS)), False),
    ]
    return arms


def run_self_test(doc_text):
    """-> (ok, rows).  Every arm must come out the way it is declared."""
    rows = []
    ok = True
    for name, text, expect_rejected in fixtures():
        findings = judge(text)
        rejected = bool(findings)
        good = (rejected == expect_rejected)
        if not good:
            ok = False
        rows.append({'name': name, 'expect_rejected': expect_rejected,
                     'rejected': rejected, 'ok': good, 'findings': findings})
    findings = judge(doc_text)
    shipped_ok = not findings
    if not shipped_ok:
        ok = False
    rows.append({'name': 'shipped-document', 'expect_rejected': False,
                 'rejected': bool(findings), 'ok': shipped_ok,
                 'findings': findings})
    return ok, rows


# --------------------------------------------------------------------------
# Entry point
# --------------------------------------------------------------------------

def main(argv):
    parser = argparse.ArgumentParser(
        description="Semantic claim checker for docs/ops/lane-contract.md's "
                    "item 7 fail-without leg.")
    parser.add_argument('--strict', action='store_true',
                        help='the gate-compatible spelling; same as the default')
    parser.add_argument('--self-test', action='store_true',
                        help='run the fixed mutant arms')
    parser.add_argument('--doc', default=None,
                        help='the document to check (default: the shipped one)')
    args = parser.parse_args(argv[1:])

    doc_path = pathlib.Path(args.doc) if args.doc else DEFAULT_DOC
    if not doc_path.is_file():
        sys.stderr.write('check_lane_contract_failwithout: cannot read %s\n'
                         % doc_path)
        return 2
    doc_text = doc_path.read_text(encoding='utf-8')

    if args.self_test:
        ok, rows = run_self_test(doc_text)
        for row in rows:
            print('%-30s %-8s %s' % (row['name'],
                                     'REJECT' if row['rejected'] else 'ACCEPT',
                                     'ok' if row['ok'] else 'UNEXPECTED'))
            for f in row['findings']:
                print('    -> %s' % f)
        if not ok:
            print('CONTROL FAILED: an arm came out the other way.')
            return 1
        print("CONTROL HOLDS: every arm came out as declared, so the "
              "shipped document's PASS is not vacuous.")
        return 0

    findings = judge(doc_text)
    if findings:
        print('check_lane_contract_failwithout: FAIL - %d finding(s)'
              % len(findings))
        for f in findings:
            print('  - %s' % f)
        return 1
    print("check_lane_contract_failwithout: PASS - item 7's taught spelling "
          "was MEASURED to certify the base leg, and the conditions item 7 "
          "requires were MEASURED to reject a stray unstaged edit, an "
          "untracked file, a revert that removed more than the fix, and the "
          "row's test file rewritten")
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
