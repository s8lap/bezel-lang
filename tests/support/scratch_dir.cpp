// Work-dir ownership and the stale-dir reaper (#11025); see scratch_dir.hpp.

#include "support/scratch_dir.hpp"

#include <chrono>
#include <cerrno>

#include <csignal>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace bezel::test::aot_detail {

namespace {

// The descriptor whose flock marks a dir as in use, or -1.
int lockDir(const fs::path& dir, int operation) {
    const int fd = ::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return -1;
    if (::flock(fd, operation) == 0) return fd;
    ::close(fd);
    return -1;
}

struct Held {
    std::mutex m;
    std::map<std::string, int> fds;
};

// Leaked on purpose: the locks must last until the process is gone, past the
// static destructors that remove the dirs.
Held& held() {
    static Held* h = new Held;
    return *h;
}

// True when s[from:to) is a non-empty run of digits.
bool allDigits(const std::string& s, std::size_t from, std::size_t to) {
    if (from >= to) return false;
    for (std::size_t i = from; i < to; ++i)
        if (s[i] < '0' || s[i] > '9') return false;
    return true;
}

// The largest pid the kernel hands out (pid_max's ceiling: 2^22 on Linux).
// A number above it is not a pid, and a dir whose name carries one is not a
// dir this reaper can judge.
constexpr long kMaxPid = 1L << 22;

// The pid a harness work dir's NAME carries, or 0 when it carries none.
//
// The shape is "<tag>_<pid>_<counter>" (the shape unique_stem() builds -
// tests/support/unique_stem.hpp): the counter is the LAST field, the pid the
// one before it.  The mkdtemp workdirs ("aotXXXXXX") carry no pid at all.
//
// #11071: the name is what tells the reaper WHO owns the dir when the maker
// took no lock.  A value that cannot be a pid (too large, absent) is 0, and
// 0 means "no owner to ask" -- the dir is then judged by the lock alone.
long pidFromHarnessWorkDir(const std::string& name) {
    const std::size_t counter = name.rfind('_');
    if (counter == std::string::npos || counter == 0) return 0;
    const std::size_t pid = name.rfind('_', counter - 1);
    if (pid == std::string::npos) return 0;
    if (!allDigits(name, pid + 1, counter)) return 0;
    if (!allDigits(name, counter + 1, name.size())) return 0;
    long v = 0;
    for (std::size_t i = pid + 1; i < counter; ++i) {
        if (v > kMaxPid) return 0;  // not a pid: do not guess
        v = v * 10 + (name[i] - '0');
    }
    return v > kMaxPid ? 0 : v;
}

// True for the dirs THIS HARNESS makes under the shared scratch base:
//   - the mkdtemp workdirs ("aotXXXXXX", makeWorkDir), and
//   - the per-process test dirs wtScratchDir() makes ("<tag>_<pid>_<counter>",
//     the shape unique_stem() builds - tests/support/unique_stem.hpp).
//
// #11071: this used to be the PREFIX list ("aot", "wt-"), and wtScratchDir()
// does NOT name its dirs "wt-..." - it names them after the tag it is given.
// So every dir whose tag did not start with "wt-" was skipped, which is most
// of them (measured: 3,685 of the 3,860 dirs under the base). The shape is
// what the harness's own makers produce, so it cannot go stale the way a
// prefix list did - and a sibling tool's scratch in the same base is none of
// these two shapes, and is never touched.
bool isHarnessWorkDir(const std::string& name) {
    if (name.rfind("aot", 0) == 0) return true;  // mkdtemp: "aotXXXXXX"
    return pidFromHarnessWorkDir(name) != 0;
}

// Is that process ALIVE?  kill(pid, 0) sends NO signal: it only asks whether
// the process may be signalled.  0 -> it exists; EPERM -> it exists and
// belongs to another user; ESRCH -> it is gone.
//
// #11071: the lock proves that a maker which HOLDS the lock is gone (the
// kernel drops the lock with the last holder).  A maker which takes no lock
// has no such proof, and age alone is not one: a process that hangs (or is
// stopped by the debugger) for longer than the age limit used to lose its
// dir.  The NAME carries the pid, so the owner can be ASKED.  A reused pid
// only DELAYS the removal of that dir (the next sweep finds the new owner
// gone), which is the safe direction.
bool processAlive(long pid) {
    if (pid <= 0) return false;
    if (::kill(static_cast<pid_t>(pid), 0) == 0) return true;
    return errno == EPERM;
}

}  // namespace

void holdWorkDir(const fs::path& dir) {
    const int fd = lockDir(dir, LOCK_SH);
    if (fd < 0) return;  // no such dir: the caller's next write reports it
    std::lock_guard<std::mutex> lk(held().m);
    if (!held().fds.emplace(dir.string(), fd).second) ::close(fd);
}

void releaseWorkDir(const fs::path& dir) {
    std::lock_guard<std::mutex> lk(held().m);
    const auto it = held().fds.find(dir.string());
    if (it == held().fds.end()) return;
    ::close(it->second);
    held().fds.erase(it);
}

void reapStaleWorkDirs() {
    static const bool once = [] {
        const int ageSec = reapAgeSec();
        if (ageSec <= 0 || keepArtifacts()) return true;  // disabled / keep mode
        std::error_code ec;
        const auto now = fs::file_time_type::clock::now();
        const auto maxAge = std::chrono::seconds(ageSec);
        for (fs::directory_iterator it(scratchBase(), ec), end;
             !ec && it != end; it.increment(ec)) {
            std::error_code ecEntry;
            const fs::path& p = it->path();
            // Only our own dirs: the mkdtemp workdirs ("aotXXXXXX") and the
            // per-process test dirs wtScratchDir() makes ("<tag>_<pid>_<n>").
            // Never touch a sibling tool's scratch that may share the base.
            const std::string name = p.filename().string();
            if (!isHarnessWorkDir(name)) continue;
            if (!fs::is_directory(p, ecEntry) || ecEntry) continue;
            // The dir of a LIVE process stays, whatever its age and whether or
            // not its maker took the lock (#11071).  The name carries the
            // pid, so the owner can be asked; the lock below can only PROVE
            // that a lock-taking maker is gone.
            if (processAlive(pidFromHarnessWorkDir(name))) continue;
            const auto mt = fs::last_write_time(p, ecEntry);
            if (ecEntry || now - mt <= maxAge) continue;
            const int fd = lockDir(p, LOCK_EX | LOCK_NB);
            if (fd < 0) continue;  // a live process holds it
            fs::remove_all(p, ecEntry);  // best-effort
            ::close(fd);
        }
        return true;
    }();
    (void)once;
}

}  // namespace bezel::test::aot_detail
