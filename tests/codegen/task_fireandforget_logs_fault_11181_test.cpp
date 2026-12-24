// Issue #11181 (§30.10, stdlib §6.7, v0.376): Task.FireAndForget(owned task) logs
// the task's fault.
//
// §30.10: "registers a continuation that logs or handles any exception the task
// produces, then disposes the task"; "supervised: exceptions thrown by the task
// are logged", in contrast to the `using var` drop, whose exceptions are
// "silently swallowed". That silence is pinned by
// checked_disposal_abandoned_continuation_1520.
//
// The report goes to stderr, which runAot does not return, so these rows run
// the program themselves and read both streams.

#include <array>
#include <cstdio>
#include <fstream>
#include <string>
#include <sys/wait.h>

#include "driver/Driver.hpp"
#include "support/driver_run_support.hpp"
#include "support/scratch_dir.hpp"
#include "support/unique_stem.hpp"
#include "test_harness.hpp"

namespace {

const std::string kNote = " (fire-and-forget task, spec §30.10)";

struct RunResult {
    bool compiled = false;
    int exitCode = -1;
    std::string output;  // stdout and stderr together
};

RunResult compileAndRun(const std::string& source) {
    const std::filesystem::path dir = wtScratchDir("wt-11181");
    const std::string stem = unique_stem("bezel_11181");
    const std::string src = (dir / (stem + ".bzl")).string();
    const std::string exe = (dir / stem).string();
    { std::ofstream out(src); out << source; }

    bezel::Driver driver;
    RunResult result;
    result.compiled = bezel::test::compileFileForTest(driver, src, exe).success;
    if (result.compiled) {
        // The time limit makes a program that hangs fail its row (exit 124).
        // ASAN_OPTIONS matters under the ASan sweep only: freed memory is
        // filled, because the runtime itself is not instrumented.
        const std::string cmd =
            "ASAN_OPTIONS=detect_leaks=0:exitcode=97:max_free_fill_size=65536:"
            "free_fill_byte=221 timeout 60 " + exe + " 2>&1";
        if (FILE* pipe = popen(cmd.c_str(), "r")) {
            std::array<char, 4096> buf;
            std::size_t n;
            while ((n = std::fread(buf.data(), 1, buf.size(), pipe)) > 0)
                result.output.append(buf.data(), n);
            const int status = pclose(pipe);
            if (status != -1 && WIFEXITED(status))
                result.exitCode = WEXITSTATUS(status);
        }
    }
    std::remove(src.c_str());
    std::remove(exe.c_str());
    return result;
}

int countOf(const std::string& text, const std::string& needle) {
    int n = 0;
    for (std::size_t at = text.find(needle); at != std::string::npos;
         at = text.find(needle, at + needle.size()))
        ++n;
    return n;
}

// An exception that counts its live instances. A program returns the count: 0
// when each instance was disposed exactly once.
const std::string kCounted =
    "module M; import System.Threading; "
    "class Counted: Exception "
    "  public static n: int := 0; "
    "  public constructor() base(\"boom\"); Counted.n := Counted.n + 1; end constructor; "
    "  destructor Counted.n := Counted.n - 1; end destructor; "
    "end Counted; ";

}  // namespace

// The task faults after the call: the continuation reports.
BEZEL_TEST(task_fireandforget_logs_fault_11181,
           fault_after_the_call_is_logged_spec_30_10) {
    RunResult r = compileAndRun(
        "module M; import System.Threading; "
        "class C "
        "  static async method Boom(): Task "
        "    await Task.Delay(5); "
        "    throw new InvalidOperationException(\"boom\"); "
        "  end Boom; "
        "  public static async method Main(): Task "
        "    Task.FireAndForget(C.Boom()); "
        "    await Task.Delay(150); "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_EQ(r.compiled, true);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.output, "System.InvalidOperationException: boom" + kNote + "\n");
}

// The task has faulted before the call: the call itself reports.
BEZEL_TEST(task_fireandforget_logs_fault_11181,
           fault_before_the_call_is_logged_and_disposed_once_spec_30_9) {
    RunResult r = compileAndRun(kCounted +
        "class C "
        "  static async method Boom(): Task throw new Counted(); end Boom; "
        "  public static async method Main(): Task<int> "
        "    Task.FireAndForget(C.Boom()); "
        "    await Task.Delay(60); "
        "    return Counted.n; "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_EQ(r.compiled, true);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.output, "M.Counted: boom" + kNote + "\n");
}

// §30.10 *Aggregation contracts*: the fault of a WhenAll is a borrow of its
// input's. The input is awaited and disposed before the aggregate's report, so
// a report without a hold on the instance reads freed memory.
BEZEL_TEST(task_fireandforget_logs_fault_11181,
           whenall_reports_a_live_borrowed_fault_spec_30_10) {
    RunResult r = compileAndRun(kCounted +
        "class C "
        "  static async method Boom(): Task "
        "    await Task.Delay(1); throw new Counted(); "
        "  end Boom; "
        "  static async method Work(): Task "
        "    using var t := C.Boom(); "
        "    using var ts: Array<Task> := [t]; "
        "    Task.FireAndForget(Task.WhenAll(ts)); "
        "    try await t; catch var ex: Counted => (); end; "
        "  end Work; "
        "  public static async method Main(): Task<int> "
        "    for var i in 0..<200 do await C.Work(); end for; "
        "    await Task.Delay(100); "
        "    return Counted.n; "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_EQ(r.compiled, true);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(countOf(r.output, "M.Counted: boom" + kNote + "\n"), 200);
}

// The same for WhenAll<T>.
BEZEL_TEST(task_fireandforget_logs_fault_11181,
           whenall_of_t_reports_a_live_borrowed_fault_spec_30_10) {
    RunResult r = compileAndRun(kCounted +
        "class C "
        "  static async method Boom(): Task<int> "
        "    await Task.Delay(1); throw new Counted(); "
        "  end Boom; "
        "  static async method Work(): Task "
        "    using var t := C.Boom(); "
        "    using var ts: Array<Task<int>> := [t]; "
        "    Task.FireAndForget(Task.WhenAll(ts)); "
        "    try var x := await t; catch var ex: Counted => (); end; "
        "  end Work; "
        "  public static async method Main(): Task<int> "
        "    for var i in 0..<200 do await C.Work(); end for; "
        "    await Task.Delay(100); "
        "    return Counted.n; "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_EQ(r.compiled, true);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(countOf(r.output, "M.Counted: boom" + kNote + "\n"), 200);
}

// Both inputs are awaited, but the second has settled when it is awaited, so
// its owner can dispose it before the aggregate has looked at it. The scan must
// not read a freed task (it hung on the freed task's lock, #11161). What such an
// aggregate reports is open (#11160), so the row does not ask.
BEZEL_TEST(task_fireandforget_logs_fault_11181,
           whenall_whose_inputs_are_gone_ends_spec_30_10) {
    RunResult r = compileAndRun(kCounted +
        "class C "
        "  static async method Boom(): Task "
        "    await Task.Delay(1); throw new Counted(); "
        "  end Boom; "
        "  static async method Work(): Task "
        "    using var a := C.Boom(); using var b := C.Boom(); "
        "    using var ts: Array<Task> := [a, b]; "
        "    using var us: Array<Task> := [b, a]; "
        "    Task.FireAndForget(Task.WhenAll(ts)); "
        "    Task.FireAndForget(Task.WhenAll(us)); "
        "    try await a; catch var ex: Counted => (); end; "
        "    try await b; catch var ex: Counted => (); end; "
        "  end Work; "
        "  public static async method Main(): Task<int> "
        "    for var i in 0..<200 do await C.Work(); end for; "
        "    await Task.Delay(100); "
        "    return Counted.n; "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_EQ(r.compiled, true);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(countOf(r.output, kNote + "\n"), 400);
}

// Four domains report at once: a report is one whole line.
BEZEL_TEST(task_fireandforget_logs_fault_11181,
           reports_of_several_domains_do_not_mix_spec_30_10) {
    RunResult r = compileAndRun(
        "module M; import System.Threading; "
        "class C "
        "  static async method Boom(): Task "
        "    await Task.Delay(1); throw new InvalidOperationException(\"boom\"); "
        "  end Boom; "
        "  static method Entry(): int "
        "    for var i in 0..<500 do Task.FireAndForget(C.Boom()); end for; "
        "    return 1; "
        "  end Entry; "
        "  public static async method Main(): Task "
        "    using var a := Domain.Spawn(C.Entry); "
        "    using var b := Domain.Spawn(C.Entry); "
        "    using var c := Domain.Spawn(C.Entry); "
        "    using var d := Domain.Spawn(C.Entry); "
        "    var s := await a + await b + await c + await d; "
        "    await Task.Delay(300); "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_EQ(r.compiled, true);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    const std::string line = "System.InvalidOperationException: boom" + kNote + "\n";
    const int whole = countOf(r.output, line);
    BEZEL_EXPECT_EQ(whole > 0, true);
    BEZEL_EXPECT_EQ(r.output.size(), static_cast<std::size_t>(whole) * line.size());
}

// The whole message, past a U+0000 and in UTF-8 at every string width; the
// chain lines of §31.4 follow the exception's own line, which carries the note.
BEZEL_TEST(task_fireandforget_logs_fault_11181,
           report_holds_the_whole_rendering_spec_31_4) {
    RunResult r = compileAndRun(
        "module M; import System.Threading; "
        "class C "
        "  static async method Inner(): Task "
        "    throw new InvalidOperationException(\"in\\0ner é\"); "
        "  end Inner; "
        "  static async method Outer(): Task "
        "    try await C.Inner(); "
        "    catch var ex: InvalidOperationException => "
        "      throw new InvalidOperationException(\"out\\0er 中😀\", ex); "
        "    end; "
        "  end Outer; "
        "  public static async method Main(): Task "
        "    Task.FireAndForget(C.Outer()); "
        "    await Task.Delay(60); "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_EQ(r.compiled, true);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    using namespace std::string_literals;
    BEZEL_EXPECT_EQ(r.output,
        "System.InvalidOperationException: out\0er 中😀"s + kNote +
        "\nCaused by: System.InvalidOperationException: in\0ner é"
        "\nSuperseded by: System.InvalidOperationException: in\0ner é\n"s);
}
