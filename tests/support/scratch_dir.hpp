// Test scratch-directory policy — the ONE definition of where test scratch
// lives, and the ONE mechanism that cleans it up.
//
// WHY THIS IS ITS OWN HEADER. These helpers used to live in aot_support.hpp,
// which pulls driver/Driver.hpp and three LLVM headers. Only the 58 test TUs
// that actually drive runAot could afford that include; the other ~100 that
// merely need a scratch directory hardcoded their own path instead, and every
// one of them hardcoded it WITHOUT cleanup. Splitting the policy into a header
// whose only dependency is <filesystem> lets every test share the one
// definition. aot_support.hpp includes this and is otherwise unchanged.
// The ownership and reaping functions are in scratch_dir.cpp, which is part of
// the harness object library every test binary links.
//
// THE LEAK THIS CLOSES (2026-08-24). 159 test files created their own scratch
// directory as `fs::path("<hardcoded>") / unique_stem("wt-<tag>")`. None of
// them removed it, and reapStaleWorkDirs() could not: it scans scratchBase()
// and matches only names beginning with "aot", so a "wt-" dir under a
// hardcoded parent missed on both counts. They accumulated without bound —
// 148,949 dirs / 41 GB under /var/tmp/bezel-scratch, plus 2,643 dirs / 12 GB
// under /tmp from the four files that hardcoded the tmpfs. The /tmp pile
// exhausted the tmpfs user quota (12,774 MB) and every write to /tmp began
// failing with EDQUOT, which wedged the session harness itself for three
// sessions before the cause was found. Per CLAUDE.md scratch must never live
// in /tmp (tmpfs is RAM); wtScratchDir() makes that structural rather than a
// rule each test file has to remember.
//
// THE MECHANISM IS BELT AND BRACES, because a test process can die without
// running destructors:
//   belt   — wtScratchDir() registers each dir for removal at process exit.
//   braces — reapStaleWorkDirs() sweeps whatever a SIGKILL left behind
//            (shard timeout, OOM cage), on the next process's first use.
//            wtScratchDir() calls it directly rather than relying on
//            makeWorkDir(): a binary that never drives runAot would
//            otherwise get the RAII half and no sweep at all. It never removes
//            a dir a live process holds (holdWorkDir), whatever the dir's age,
//            which is what makes it safe beside other test processes; and
//            since #11071 it never removes a dir whose NAME carries the pid
//            of a live process either, so a maker that takes no lock is
//            protected by the same rule (the name is what says who the owner
//            is; see reapStaleWorkDirs() below).
// BEZEL_AOT_KEEP disables both, for debugging.

#pragma once

#include <cstdlib>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <system_error>
#include <vector>

#include <unistd.h>

#include "support/unique_stem.hpp"

namespace bezel::test {

namespace aot_detail {

namespace fs = std::filesystem;

inline bool keepArtifacts() { return std::getenv("BEZEL_AOT_KEEP") != nullptr; }

// Minimum age (seconds) before a work dir that NO LIVE PROCESS HOLDS is
// removed (qr1 N1). Default 1800s (30 min). The age is not what protects a
// running process's dir (holdWorkDir does, however long the process runs,
// #11025; and since #11071 the pid in the dir's NAME does too, for a maker
// that takes no lock); it keeps a dead process's artifacts around long enough
// to be inspected. BEZEL_AOT_REAP_AGE_SEC overrides; 0 disables the reaper.
inline int reapAgeSec() {
    static const int v = [] {
        const char* e = std::getenv("BEZEL_AOT_REAP_AGE_SEC");
        if (!e || *e == '\0') return 1800;
        int n = std::atoi(e);
        return n >= 0 ? n : 1800;
    }();
    return v;
}

inline const std::string& cacheDir() {
    // Leaked on purpose (never destroyed): the BEZEL_AOT_CACHE_STATS atexit hook
    // reads this AT PROCESS TEARDOWN, after ordinary function-local statics have
    // already run their destructors. A leaked object has no destructor to race.
    static const std::string* v = [] {
        const char* e = std::getenv("BEZEL_AOT_CACHE_DIR");
        return new std::string((e && *e) ? e
                                         : "/var/tmp/bezel-scratch/aot-bincache");
    }();
    return *v;
}

// Base scratch dir for per-run temp artifacts — the per-test workdir holding the
// emitted object, the linked executable, and the program's own run.
//
// COLOCATED WITH THE CACHE, BY CONSTRUCTION. storeToCache() and
// installFromCache() both PREFER fs::create_hard_link and fall back to a full
// byte copy, and a hardlink only works WITHIN ONE FILESYSTEM. That invariant
// used to hold by accident — both paths were hardcoded siblings under
// /var/tmp/bezel-scratch — and then the bincache was pointed at a faster
// spindle (a symlink to /mnt/fast), which silently turned every store and every
// hit into a cross-device copy. Nothing failed; the harness just got slower,
// and the comment on installFromCache went on asserting "the cache and workdir
// share /var/tmp" for months. Deriving the workdir from the cache makes the
// invariant hold by construction instead of by two paths agreeing.
//
// Measured 2026-08-21, 1,266-test ASan slice, empty cache, conc=8, one variable:
//     workdir on /var/tmp (a 7200 RPM ST2000DM008): 211s, 5.2 GB in 3345 files
//     workdir beside the cache on NVMe            : 140s, 2.7 GB in 3345 files
// 34% faster, and HALF the bytes for the same file count — the exe-key and
// link-key entries are two hardlinks to one inode instead of two copies.
//
// When the cache dir is a plain directory this reproduces the historical path
// exactly, so a box without the symlink sees no change. Per CLAUDE.md the base
// must never be /tmp (tmpfs is RAM); the fallback keeps /var/tmp. An explicit
// BEZEL_AOT_SCRATCH_DIR overrides.
inline const std::string& scratchBase() {
    static const std::string* v = [] {
        if (const char* e = std::getenv("BEZEL_AOT_SCRATCH_DIR"); e && *e)
            return new std::string(e);
        std::error_code ec;
        const fs::path c = fs::weakly_canonical(fs::path(cacheDir()), ec);
        if (!ec && c.has_parent_path() && !c.parent_path().empty())
            return new std::string((c.parent_path() / "aot-harness").string());
        return new std::string("/var/tmp/bezel-scratch/aot-harness");
    }();
    return *v;
}

// OWNERSHIP OF A WORK DIR (#11025). The process that makes one of the
// harness's work dirs ("<tag>_<pid>_<counter>" or "aotXXXXXX") holds a shared
// flock on the directory itself, and the reaper removes only a dir it can lock
// exclusively. The kernel drops the lock when the last process holding it
// dies, however it dies, so there is no pid to record or to see reused. A
// forked child shares its parent's lock; the descriptor is close-on-exec, so a
// program the harness execs does not.
void holdWorkDir(const fs::path& dir);
void releaseWorkDir(const fs::path& dir);

// qr1 N1: once per process, remove the leftover work dirs under scratchBase().
// WorkDir and wtScratchDir clean up on every normal path; what is left is from
// a process that was killed (the shard timeout, the OOM cage). A dir goes only
// if no live process holds it AND it is older than reapAgeSec().
//
// WHICH DIRS (#11071). The reaper considers the dirs THIS harness makes under
// the base - the mkdtemp workdirs ("aotXXXXXX") and the per-process test dirs
// wtScratchDir() makes ("<tag>_<pid>_<counter>") - recognised by that SHAPE.
// It used to recognise them by the PREFIX list ("aot", "wt-"), and
// wtScratchDir() names a dir after the tag it is given, so every dir whose tag
// did not start with "wt-" was skipped: most of them (measured: 3,685 of the
// 3,860 dirs under the base, 2026-12-23).
//
// A MAKER THAT TAKES NO LOCK. The ownership rule of #11025 could not be
// applied to such a dir (the exclusive flock succeeds, so the lock proves
// nothing about the owner), and age alone is not a proof that the owner is
// gone: a process that hangs, or is stopped by a debugger, for longer than
// the age limit used to lose its dir. The NAME carries the pid, so the owner
// can be ASKED: a dir whose pid is a live process stays, whatever its age and
// whether or not its maker took the lock. A reused pid only DELAYS that
// dir's removal (the next sweep finds the new owner gone), which is the safe
// direction.
//
// So the rule a dir must satisfy to be removed is: its name is one of ours,
// its pid (when its name carries one) is NOT a live process, its mtime is
// older than reapAgeSec(), and it can be locked exclusively.
void reapStaleWorkDirs();

}  // namespace aot_detail

}  // namespace bezel::test

namespace bezel_test {

// A per-process scratch directory named "wt-<tag>_<pid>_<counter>", created
// under the shared scratch base (never /tmp — see the file comment) and
// removed at process exit.
//
// MEMOISED PER TAG, which is what makes this a drop-in for the 159 call sites
// it replaces. Each of those was a function-local `static const fs::path dir`,
// i.e. exactly one directory per call site per process, shared by every test
// in the TU — tests routinely write a file under it in one test and read it
// back in another. A helper that minted a fresh directory per call would
// compile everywhere and break exactly those tests, so the memo is load-
// bearing, not an optimisation. The reference is into a std::map, whose nodes
// are address-stable across later insertions.
//
// The per-process stem (unique_stem: getpid + atomic counter) is what keeps
// concurrent shards from racing each other's files.
inline const std::filesystem::path& wtScratchDir(const char* tag) {
    namespace fs = std::filesystem;
    namespace detail = bezel::test::aot_detail;

    struct State {
        std::mutex m;
        std::map<std::string, fs::path> dirs;
        const pid_t owner = ::getpid();
        // belt: remove what this process created, on the normal exit path. A
        // forked child that calls exit() runs this too, and the dirs are not its.
        ~State() {
            if (detail::keepArtifacts() || ::getpid() != owner) return;
            std::error_code ec;
            for (const auto& entry : dirs) fs::remove_all(entry.second, ec);
        }
    };
    static State state;

    // braces: sweep prior-run leaks once per process. This call is why the
    // guarantee is real for binaries that never touch runAot — the reaper
    // otherwise fires only from makeWorkDir(), so a process using wtScratchDir
    // alone would have had the RAII half and nothing else. Both halves are
    // needed: RAII cannot run when the shard is SIGKILLed (BEZEL_SHARD_TIMEOUT,
    // OOM cage), which is exactly how the 2026-08-24 pile accumulated.
    detail::reapStaleWorkDirs();

    std::lock_guard<std::mutex> lk(state.m);
    auto it = state.dirs.find(tag);
    if (it == state.dirs.end()) {
        fs::path dir = fs::path(detail::scratchBase()) / unique_stem(tag);
        std::error_code ec;
        fs::create_directories(dir, ec);
        detail::holdWorkDir(dir);
        it = state.dirs.emplace(tag, std::move(dir)).first;
    }
    return it->second;
}

}  // namespace bezel_test

// Test files call this unqualified, as they already do for unique_stem().
using bezel_test::wtScratchDir;
