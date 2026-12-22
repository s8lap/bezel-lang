// The harness never removes the work dir of a live process (#11025). The reaper
// used to go by age alone, so a test process older than the age limit lost its
// directories to the next process that started.
//
// The rows drive the real reaper in real test processes: this binary is run
// again with BEZEL_AOT_SCRATCH_DIR pointing at a private directory, so nothing
// under the shared scratch base can be reaped by them.

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "support/aot_harness.hpp"
#include "support/scratch_dir.hpp"
#include "test_harness.hpp"

namespace {

namespace fs = std::filesystem;
namespace aot = bezel::test::aot_detail;

// Set for a child run of the probe row: it writes the dirs it made to this file
// and then stops itself, staying alive with them until it is killed.
constexpr const char* kHoldEnv = "BEZEL_REAP_PROBE_HOLD";
// Set for every child run of the probe row.
constexpr const char* kProbeEnv = "BEZEL_REAP_PROBE";

// Runs the probe row of this binary in a new process whose scratch base is
// `base`. Returns its pid, or -1.
pid_t startProbe(const fs::path& base, const fs::path& holdReport) {
    const pid_t pid = ::fork();
    if (pid != 0) return pid;
    ::setenv("BEZEL_AOT_SCRATCH_DIR", base.c_str(), 1);
    ::setenv("BEZEL_AOT_REAP_AGE_SEC", "1800", 1);
    ::setenv("BEZEL_TEST_FILTER", "reap_probe_child_11025", 1);
    ::setenv(kProbeEnv, "1", 1);
    if (holdReport.empty())
        ::unsetenv(kHoldEnv);
    else
        ::setenv(kHoldEnv, holdReport.c_str(), 1);
    for (const char* v : {"BEZEL_AOT_KEEP", "BEZEL_TEST_LIST",
                          "BEZEL_TEST_ENUMERATE", "BEZEL_SHARD_COUNT",
                          "BEZEL_SHARD_INDEX", "BEZEL_SHARD_SUMMARY",
                          "BEZEL_RESULTS_CACHE", "BEZEL_RESULTS_CACHE_KEYS"})
        ::unsetenv(v);
    ::execl("/proc/self/exe", "reap_probe_child_11025",
            static_cast<char*>(nullptr));
    ::_Exit(127);
}

// A later test process: its first use of the harness runs the reaper.
bool runReaper(const fs::path& base) {
    const pid_t pid = startProbe(base, {});
    int status = 0;
    return pid > 0 && ::waitpid(pid, &status, 0) == pid &&
           WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

void makeOld(const fs::path& dir) {
    fs::last_write_time(
        dir, fs::file_time_type::clock::now() - std::chrono::hours(2));
}

}  // namespace

// Not a check by itself: the body of the child processes above.
BEZEL_TEST(scratch_dir_reap, reap_probe_child_11025) {
    if (!std::getenv(kProbeEnv)) return;
    const fs::path tagDir = wtScratchDir("wt-reap-probe");  // runs the reaper
    const char* report = std::getenv(kHoldEnv);
    if (!report) return;
    const std::string workDir = aot::makeWorkDir();
    { std::ofstream(report) << tagDir.string() << '\n' << workDir << '\n'; }
    ::raise(SIGSTOP);
}

BEZEL_TEST(scratch_dir_reap, only_a_dead_process_loses_its_old_work_dirs) {
    const fs::path& dir = wtScratchDir("wt-reap-11025");
    const fs::path base = dir / "base";
    const fs::path report = dir / "owner.txt";
    fs::create_directories(base);

    const pid_t owner = startProbe(base, report);
    int status = 0;
    BEZEL_EXPECT_TRUE(owner > 0 &&
                      ::waitpid(owner, &status, WUNTRACED) == owner &&
                      WIFSTOPPED(status));
    if (::bezel::test::currentTestFailed()) return;

    std::string tagDir, workDir;
    std::ifstream in(report);
    std::getline(in, tagDir);
    std::getline(in, workDir);
    BEZEL_EXPECT_TRUE(fs::is_directory(tagDir));
    BEZEL_EXPECT_TRUE(fs::is_directory(workDir));
    if (::bezel::test::currentTestFailed()) {
        ::kill(owner, SIGKILL);
        ::waitpid(owner, &status, 0);
        return;
    }

    // Alive, and both dirs older than the limit: they stay.
    makeOld(tagDir);
    makeOld(workDir);
    BEZEL_EXPECT_TRUE(runReaper(base));
    BEZEL_EXPECT_TRUE(fs::is_directory(tagDir));
    BEZEL_EXPECT_TRUE(fs::is_directory(workDir));

    // Killed, so no destructor ran: the same dirs are leftovers, and go.
    ::kill(owner, SIGKILL);
    BEZEL_EXPECT_EQ(::waitpid(owner, &status, 0), owner);
    BEZEL_EXPECT_TRUE(fs::is_directory(tagDir));
    BEZEL_EXPECT_TRUE(runReaper(base));
    BEZEL_EXPECT_FALSE(fs::exists(tagDir));
    BEZEL_EXPECT_FALSE(fs::exists(workDir));
}

// exit() in a forked child runs the static destructors it inherited. They must
// not remove the parent's dirs.
BEZEL_TEST(scratch_dir_reap, exit_in_a_forked_child_keeps_the_parents_dirs) {
    const fs::path& dir = wtScratchDir("wt-reap-11025-fork");
    std::cout.flush();
    std::fflush(nullptr);
    const pid_t pid = ::fork();
    if (pid == 0) std::exit(0);
    int status = 0;
    BEZEL_EXPECT_TRUE(pid > 0 && ::waitpid(pid, &status, 0) == pid);
    BEZEL_EXPECT_TRUE(fs::is_directory(dir));
}
