#!/usr/bin/env python3
"""ratchet_sweep_store — remember a GREEN ratchet sweep of one exact state.

scripts/ratchet_sweep.sh is the only caller.  A sweep costs minutes, and the
same clean commit is swept more than once: by its author, by
scripts/handback_check.sh before the review, and again at the pick.  This
module lets the later ones print the first one's table.

THE RULE: a stored result must never hide a red check.  So the key covers every
input a checker reads, and whatever cannot be keyed switches the reuse OFF (the
sweep then simply runs).  Nothing here ever turns a red into a green: the only
thing stored is a sweep in which every checker passed.

WHAT THE KEY COVERS, and which checker makes it necessary:
  * the worktree path and its HEAD^{tree}.  The path is in the key because
    bezelc and build/compile_commands.json embed it, so two worktrees are never
    one state;
  * HEAD and origin/main (check_commit_trailers reads the MESSAGES of
    origin/main..HEAD, which no tree hash covers; check_run_state_copies asks
    for ancestry in origin/main);
  * bezelc's bytes (check_internal_residual) and build/compile_commands.json
    (check_dangling_capture);
  * the ignore rules outside the tree (check_lit_sources_not_ignored);
  * the installed system packages (the rpm database's stamp), and the
    identity of the tools the checkers start: clang++, python3, git, bash.
    `clang++` may be ccache, which looks the compiler up in the rest of PATH, so
    what `clang++ --version` answers (version and directory) is keyed too;
  * the environment variables that can change a checker or a tool.

WHAT SWITCHES IT OFF:
  * a tree that is not clean, untracked files included;
  * an index entry flagged assume-unchanged or skip-worktree, which hides an
    edit from `git status`;
  * an IGNORED file outside build/, scratch/ and the caches: the checkers walk
    the file system, so they read files that `git status` does not show;
  * a bezelc that check_internal_residual itself calls missing or STALE.  Its
    own functions decide that, on every reuse, so the rule has one home (#5011);
  * a system without the rpm database (nothing else names the headers and
    libraries clang reads).

A sweep that is going to run drops the stored result first, so a RED that cannot
be written (a full or read-only disk) leaves no PASS behind.

A finding: the sweep calls `red`, which marks the key.  A marked key is never
served and never stored again, so a checker that fails once in two runs keeps
being run.  A checker that did not measure (a timeout, a refusal) is no finding:
the sweep is RED, and nothing is stored or marked.

Commands (REPO is an absolute path; every one recomputes the key itself, so a
tree that moved between two calls is noticed):
  key REPO                       print the key, then the path of its lock file;
                                 exit 1 with the reason on stderr
  get REPO KEY CHECK...          exit 0 and print the stored result (line 1: when
                                 and how long, then one checker per line);
                                 exit 1: nothing stored, the key still holds;
                                 exit 2: the state is no longer KEY's
  put REPO KEY START_NS SECONDS CHECK...
                                 store a green sweep that began at START_NS
  drop KEY                       forget the stored result, before a sweep runs
  red KEY                        a checker had a finding under KEY
"""

import hashlib
import importlib.util
import json
import os
import re
import shutil
import subprocess
import sys
import time

SCHEMA = 'bezel.ratchet-sweep.v1'
DEFAULT_DIR = '/mnt/fast/ratchet-sweep-store'
MAX_AGE_S = 3 * 86400
MAX_ENTRIES = 200
# The kernel stamps ctime from a clock that lags by up to one tick.
CTIME_MARGIN_NS = 50_000_000

RPMDB = '/usr/lib/sysimage/rpm/rpmdb.sqlite'
TOOLS = ('clang++', 'python3', 'git', 'bash')
ENV_RE = re.compile(
    r'^(BEZEL.*|PYTHON.*|GIT_.*|LD_.*|LC_.*|LANG|LANGUAGE|CC|CXX|CPATH|'
    r'C_INCLUDE_PATH|CPLUS_INCLUDE_PATH|COMPILER_PATH|LIBRARY_PATH|'
    r'CCC_OVERRIDE_OPTIONS|CLANG_.*|GCC_.*|XDG_CONFIG_HOME)$')
IGNORED_OK_RE = re.compile(
    r'^(build/|scratch/|\.pytest_cache/|(.*/)?__pycache__/)')
KEY_RE = re.compile(r'^[0-9a-f]{64}$')


class NoReuse(Exception):
    """This state cannot be keyed: the sweep must run."""


def store_dir():
    return os.environ.get('BEZEL_RATCHET_SWEEP_STORE') or DEFAULT_DIR


def git(repo, *args, ok=(0,)):
    r = subprocess.run(['git', '-C', repo, *args], capture_output=True)
    if r.returncode not in ok:
        raise NoReuse('git %s failed: %s' % (
            args[0], r.stderr.decode('utf-8', 'replace').strip()[:200]))
    return os.fsdecode(r.stdout)


def file_sha(path):
    """The sha256 of a file's bytes; 'absent' when there is no such file."""
    h = hashlib.sha256()
    try:
        with open(path, 'rb') as fh:
            for chunk in iter(lambda: fh.read(1 << 20), b''):
                h.update(chunk)
    except FileNotFoundError:
        return 'absent'
    except OSError as exc:
        raise NoReuse('cannot read %s: %s' % (path, exc))
    return h.hexdigest()


def stamp(path):
    st = os.stat(path)
    return '%s size=%d mtime=%d ino=%d' % (
        os.path.realpath(path), st.st_size, st.st_mtime_ns, st.st_ino)


def compiler_version():
    """What the clang++ in PATH says it is, through ccache too."""
    if not shutil.which('clang++'):
        return 'absent'
    r = subprocess.run(['clang++', '--version'], capture_output=True)
    if r.returncode:
        raise NoReuse('clang++ --version failed')
    return repr(r.stdout)


def require_clean(repo):
    st = git(repo, '-c', 'core.fsmonitor=false', 'status', '--porcelain',
             '--untracked-files=normal', '--ignore-submodules=none')
    if st:
        raise NoReuse('the tree has uncommitted or untracked changes')
    hidden = [l for l in git(repo, 'ls-files', '-v').splitlines()
              if not l.startswith('H ')]
    if hidden:
        raise NoReuse('the index hides changes of %s' % hidden[0][2:])
    ignored = git(repo, 'ls-files', '-z', '--others', '--ignored',
                  '--exclude-standard', '--directory').split('\0')
    for path in ignored:
        if path and not IGNORED_OK_RE.match(path):
            raise NoReuse('an ignored file is in the tree: %s' % path)


def usable_bezelc(repo):
    """The bezelc check_internal_residual would run, by its own rules."""
    checker = os.path.join(repo, 'scripts', 'check_internal_residual.py')
    if not os.path.exists(checker):
        return os.path.join(repo, 'build', 'bezelc')
    try:
        spec = importlib.util.spec_from_file_location('_residual', checker)
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        bezelc = mod.find_bezelc()
        mod.check_staleness(bezelc)
    except SystemExit:
        raise NoReuse('check_internal_residual refuses this bezelc')
    except Exception as exc:  # noqa: BLE001 - any surprise means: run it
        raise NoReuse('cannot ask check_internal_residual: %r' % exc)
    return str(bezelc)


def ignore_rules(repo):
    paths = [os.path.join(repo, git(
        repo, 'rev-parse', '--git-path', 'info/exclude').strip())]
    configured = git(repo, 'config', '--type=path', '--get-all',
                     'core.excludesFile', ok=(0, 1)).split('\n')
    paths += [p for p in configured if p]
    config_home = os.environ.get('XDG_CONFIG_HOME') or os.path.expanduser('~/.config')
    paths.append(os.path.join(config_home, 'git', 'ignore'))
    return ['%s %s' % (p, file_sha(p)) for p in paths]


def components(repo):
    """Everything the key covers, as readable lines; NoReuse when it cannot."""
    require_clean(repo)
    bezelc = usable_bezelc(repo)
    compile_db = os.path.join(repo, 'build', 'compile_commands.json')
    out = ['schema=' + SCHEMA,
           'worktree=' + os.path.realpath(repo),
           'tree=' + git(repo, 'rev-parse', '--verify', 'HEAD^{tree}').strip(),
           'head=' + git(repo, 'rev-parse', '--verify', 'HEAD^{commit}').strip(),
           # No such ref is a state too: the output is then empty.
           'origin_main=' + git(repo, 'rev-parse', '--verify', '--quiet',
                                'refs/remotes/origin/main^{commit}',
                                ok=(0, 1)).strip(),
           'core_config=' + repr(git(repo, 'config', '--get-regexp', r'^core\.',
                                     ok=(0, 1))),
           'bezelc=%s %s' % (os.path.realpath(bezelc), file_sha(bezelc)),
           'compile_db=' + file_sha(compile_db)]
    out += ['ignore=' + r for r in ignore_rules(repo)]
    try:
        out.append('packages=' + stamp(RPMDB))
    except OSError:
        raise NoReuse('no rpm database: the system headers cannot be named')
    for tool in TOOLS:
        path = shutil.which(tool)
        out.append('tool.%s=%s' % (tool, stamp(path) if path else 'absent'))
    out.append('clang++ --version=' + compiler_version())
    out.append('python=' + sys.version.replace('\n', ' '))
    out += ['env.%s=%s' % (k, v) for k, v in sorted(os.environ.items())
            if ENV_RE.match(k)]
    return out


def key_of(parts):
    return hashlib.sha256('\0'.join(parts).encode('utf-8', 'surrogateescape')).hexdigest()


def changed_since(repo, start_ns):
    """A path the sweep reads whose ctime is newer than its start, or None.

    An edit that was undone before the sweep ended leaves the key as it was,
    but some checkers read the edited bytes.  ctime cannot be set back.
    """
    paths = {''}
    for rel in git(repo, 'ls-files', '-z').split('\0'):
        while rel and rel not in paths:
            paths.add(rel)
            rel = os.path.dirname(rel)
    paths |= {'build/bezelc', 'build/compile_commands.json'}
    for rel in paths:
        try:
            if os.lstat(os.path.join(repo, rel)).st_ctime_ns > start_ns - CTIME_MARGIN_NS:
                return rel or '.'
        except FileNotFoundError:
            if not rel.startswith('build/'):
                return rel
    return None


def entry_path(key):
    return os.path.join(store_dir(), key + '.json')


def red_path(key):
    return os.path.join(store_dir(), key + '.red')


def prune(directory):
    """Drop what is older than MAX_AGE_S, then the oldest beyond MAX_ENTRIES."""
    files = []
    for name in os.listdir(directory):
        path = os.path.join(directory, name)
        try:
            files.append((os.stat(path).st_mtime, path))
        except FileNotFoundError:
            continue
    files.sort(reverse=True)
    oldest = time.time() - MAX_AGE_S
    entries = 0
    for mtime, path in files:
        entries += path.endswith('.json')
        if mtime < oldest or (path.endswith('.json') and entries > MAX_ENTRIES):
            try:
                os.unlink(path)
            except FileNotFoundError:
                pass


def cmd_key(repo):
    parent = os.path.dirname(store_dir().rstrip('/'))
    if not os.path.isdir(parent):
        raise NoReuse('%s does not exist' % parent)
    key = key_of(components(repo))
    os.makedirs(store_dir(), exist_ok=True)
    print(key)
    print(os.path.join(store_dir(), key + '.lock'))
    return 0


def cmd_get(repo, key, *checks):
    parts = components(repo)
    if key_of(parts) != key:
        raise NoReuse('the state changed while the sweep waited')
    if os.path.exists(red_path(key)):
        return 1
    try:
        with open(entry_path(key), encoding='utf-8') as fh:
            entry = json.load(fh)
        fits = (entry['components'] == parts and entry['checks'] == list(checks)
                and 0 <= time.time() - entry['at'] <= MAX_AGE_S)
        when = time.strftime('%Y-%m-%dT%H:%M:%SZ', time.gmtime(entry['at']))
        seconds = int(entry['seconds'])
    except (OSError, ValueError, KeyError, TypeError):
        return 1        # absent or damaged: run the sweep
    if not fits:
        return 1
    print('measured %s in %d s' % (when, seconds))
    print('\n'.join(checks))
    return 0


def cmd_put(repo, key, start_ns, seconds, *checks):
    parts = components(repo)
    if key_of(parts) != key:
        raise NoReuse('the state changed during the sweep')
    changed = changed_since(repo, int(start_ns))
    if changed:
        raise NoReuse('%s changed during the sweep' % changed)
    if os.path.exists(red_path(key)):
        raise NoReuse('a checker was RED on this state before')
    tmp = '%s.%d.tmp' % (entry_path(key), os.getpid())
    with open(tmp, 'w', encoding='utf-8') as fh:
        json.dump({'components': parts, 'checks': list(checks),
                   'at': int(time.time()), 'seconds': int(seconds)}, fh, indent=1)
    os.replace(tmp, entry_path(key))
    prune(store_dir())
    return 0


def cmd_drop(key):
    try:
        os.unlink(entry_path(key))
    except FileNotFoundError:
        pass
    return 0


def cmd_red(key):
    # The stored result goes first: a full disk may refuse the mark.
    cmd_drop(key)
    with open(red_path(key), 'w', encoding='utf-8'):
        pass
    return 0


COMMANDS = {'key': (cmd_key, 1), 'get': (cmd_get, 2), 'put': (cmd_put, 4),
            'drop': (cmd_drop, 1), 'red': (cmd_red, 1)}


def main(argv):
    if not argv or argv[0] not in COMMANDS or len(argv) - 1 < COMMANDS[argv[0]][1]:
        print(__doc__, file=sys.stderr)
        return 2
    name, args = argv[0], argv[1:]
    if name in ('get', 'put') and not KEY_RE.match(args[1]) \
            or name in ('drop', 'red') and not KEY_RE.match(args[0]):
        print('ratchet_sweep_store: not a key', file=sys.stderr)
        return 2
    try:
        return COMMANDS[name][0](*args)
    except (NoReuse, OSError) as exc:
        print('ratchet_sweep: no reuse: %s' % exc, file=sys.stderr)
        return 1 if name == 'key' else 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
