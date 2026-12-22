// Work-dir ownership and the stale-dir reaper (#11025); see scratch_dir.hpp.

#include "support/scratch_dir.hpp"

#include <chrono>

#include <fcntl.h>
#include <sys/file.h>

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
            // per-process test dirs ("wt-<tag>_<pid>_<n>", see wtScratchDir).
            // Never touch a sibling tool's scratch that may share the base.
            const std::string name = p.filename().string();
            if (name.rfind("aot", 0) != 0 && name.rfind("wt-", 0) != 0) continue;
            if (!fs::is_directory(p, ecEntry) || ecEntry) continue;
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
