// Regression rows for #9812 (stdlib §7.4 / §3.2, spec §7.5, v0.360): `?.` on a
// non-null `TextReader?` or `Encoding?` receiver.
//
// THE DEFECT. After #9797 gave both nullable built-ins the `{i8 hasValue; i32}`
// carrier, `r?.ReadLine()` / `e?.GetByteCount(s)` over a receiver HOLDING a
// value was not lowered: the call degraded to null behind an `internal:` note
// (#2434) and the program exited 0 with the wrong result. §7.5: the receiver is
// evaluated once; if null the access does not occur, otherwise the member
// resolves as the `.` spelling resolves it.
//
// THE RUNNER is the #9303 rows' harness (the real AOT path, generated-code
// ASan + LeakSanitizer ON, fd 0 carrying the input).

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "driver/Driver.hpp"
#include "support/aot_support.hpp"
#include "support/scratch_dir.hpp"
#include "support/unique_stem.hpp"
#include "test_harness.hpp"


using bezel::test::runAot;

namespace {

// ---------------------------------------------------------------------------
// The runner — the REAL AOT path, with fd 0 carrying the row's input and the
// leak oracle armed (the #9213 rows' harness).
// ---------------------------------------------------------------------------

struct RunOutcome {
    bool compiled = false;
    int exitCode = -1;
    std::string stdoutText;
    std::string stderrText;
};

const std::filesystem::path& tr9812ScratchDir() {
    return wtScratchDir("wt-tr9812");
}

std::string slurp(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in),
                       std::istreambuf_iterator<char>());
}

RunOutcome runWithStdin(const std::string& source,
                        const std::string& stdinText) {
    auto dir = tr9812ScratchDir();
    std::string stem = unique_stem("bezel_tr9812");
    std::string src = (dir / (stem + ".bzl")).string();
    std::string exe = (dir / stem).string();
    std::string outf = (dir / (stem + ".stdout")).string();
    std::string errf = (dir / (stem + ".stderr")).string();
    std::string inf = (dir / (stem + ".stdin")).string();
    {
        std::ofstream out(src);
        out << source;
    }
    {
        std::ofstream in(inf, std::ios::binary);
        in << stdinText;
    }
    RunOutcome o;
    bezel::Driver driver;
    bezel::codegen::CodegenOptions opts;
    // The generated code is instrumented and LeakSanitizer checks it at exit.
    // `abort_on_error=0` so a sanitizer finding PRINTS a report and exits 99
    // rather than SIGABRT, and `exitcode=99` so the finding is
    // distinguishable from the program's own exit status (the #4532 lesson).
    opts.sanitizeAddress = true;
    opts.checkedContracts = true;
    bezel::CompileResult r = driver.compileFile(src, exe, /*deps=*/{}, opts);
    o.compiled = r.success;
    if (r.success) {
        pid_t pid = ::fork();
        if (pid == 0) {
            ::setenv("ASAN_OPTIONS",
                     "detect_leaks=1:exitcode=99:abort_on_error=0", 1);
            int fd0 = ::open(inf.c_str(), O_RDONLY);
            int fd1 = ::open(outf.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
            int fd2 = ::open(errf.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
            if (fd0 < 0 || fd1 < 0 || fd2 < 0) ::_exit(126);
            ::dup2(fd0, 0);
            ::dup2(fd1, 1);
            ::dup2(fd2, 2);
            ::close(fd0);
            ::close(fd1);
            ::close(fd2);
            ::execl(exe.c_str(), exe.c_str(), (char*)nullptr);
            ::_exit(127);
        }
        if (pid > 0) {
            int status = 0;
            ::waitpid(pid, &status, 0);
            if (WIFEXITED(status)) o.exitCode = WEXITSTATUS(status);
            else if (WIFSIGNALED(status)) o.exitCode = 128 + WTERMSIG(status);
            o.stdoutText = slurp(outf);
            o.stderrText = slurp(errf);
        }
    }
    std::remove(src.c_str());
    std::remove(exe.c_str());
    std::remove(outf.c_str());
    std::remove(errf.c_str());
    std::remove(inf.c_str());
    return o;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0. The
// same shape as `expectNoLeak` in the #9213 rows.
void expectNoLeak(const RunOutcome& o) {
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        o.stderrText, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(o.stderrText.find("ERROR: LeakSanitizer") ==
                       std::string::npos);
    BEZEL_EXPECT_TRUE(o.stderrText.find("ERROR: AddressSanitizer") ==
                       std::string::npos);
}



std::string mainWith(const std::string& decls, const std::string& body) {
    return "module P; import System.IO; import System.Text;\n" + decls +
           "public class Program\n"
           "  public static method Main(): int\n"
           "    var a: TextReader := Console.In;\n"
           "    var b: TextReader? := a;\n" + body +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

}  // namespace

// ReadLine through `?.`, read three times from "one\ntwo\n": the third is EOF,
// null, so `??` supplies the fallback. 200x loop of the line producer is the
// leak leg (every minted line is released).
BEZEL_TEST(textreader_nullcond_9812, read_line_non_null_receiver_7_5) {
    auto o = runWithStdin(mainWith("",
        "    for var i in 0..<3 do\n"
        "      var l: string? := b?.ReadLine();\n"
        "      Console.WriteLine(l ?? \"EOF\");\n"
        "    end;\n"),
        "one\ntwo\n");
    BEZEL_EXPECT_TRUE(o.compiled);
    BEZEL_EXPECT_EQ(o.exitCode, 0);
    BEZEL_EXPECT_EQ(o.stdoutText, std::string("one\ntwo\nEOF\n"));
    expectNoLeak(o);
}

BEZEL_TEST(textreader_nullcond_9812, read_line_loop_200_no_leak_7_5) {
    std::string in;
    for (int i = 0; i < 200; ++i) in += "line" + std::to_string(i) + "\n";
    auto o = runWithStdin(mainWith("",
        "    var total: int := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var l: string? := b?.ReadLine();\n"
        "      if l <> null then total += l!.Length; end;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"), in);
    BEZEL_EXPECT_TRUE(o.compiled);
    BEZEL_EXPECT_EQ(o.exitCode, 0);
    // "line0".."line9" 5, "line10".."line99" 6, "line100".."line199" 7.
    BEZEL_EXPECT_EQ(o.stdoutText,
                    std::to_string(10 * 5 + 90 * 6 + 100 * 7) + "\n");
    expectNoLeak(o);
}

// Read: the next code point as an int, -1 at EOF (a PRESENT int? holding -1).
BEZEL_TEST(textreader_nullcond_9812, read_non_null_receiver_7_5) {
    auto o = runWithStdin(mainWith("",
        "    var c1: int? := b?.Read();\n"
        "    var c2: int? := b?.Read();\n"
        "    var c3: int? := b?.Read();\n"
        "    Console.WriteLine((c1 ?? -9).ToString() + \" \" + (c2 ?? -9).ToString() + \" \" + (c3 ?? -9).ToString());\n"),
        "ab");
    BEZEL_EXPECT_TRUE(o.compiled);
    BEZEL_EXPECT_EQ(o.exitCode, 0);
    BEZEL_EXPECT_EQ(o.stdoutText, std::string("97 98 -1\n"));
    expectNoLeak(o);
}

// ReadToEnd: the rest of the input.
BEZEL_TEST(textreader_nullcond_9812, read_to_end_non_null_receiver_7_5) {
    auto o = runWithStdin(mainWith("",
        "    var first: string? := b?.ReadLine();\n"
        "    var rest: string? := b?.ReadToEnd();\n"
        "    Console.WriteLine((first ?? \"none\") + \"|\" + (rest ?? \"none\").Length.ToString());\n"),
        "one\ntwo\nthree\n");
    BEZEL_EXPECT_TRUE(o.compiled);
    BEZEL_EXPECT_EQ(o.exitCode, 0);
    BEZEL_EXPECT_EQ(o.stdoutText, std::string("one|10\n"));
    expectNoLeak(o);
}

// A PARAMETER receiver and a FIELD receiver, each holding the reader, and a
// null parameter (the receiver-null edge: nothing is read).
BEZEL_TEST(textreader_nullcond_9812, parameter_and_field_receivers_7_5) {
    auto o = runWithStdin(mainWith(
        "class Holder\n"
        "  public r: TextReader? := null;\n"
        "end Holder;\n"
        "class Util\n"
        "  public static method Line(r: TextReader?): string\n"
        "    var l: string? := r?.ReadLine();\n"
        "    return l ?? \"none\";\n"
        "  end Line;\n"
        "end Util;\n",
        "    Console.WriteLine(Util.Line(b));\n"
        "    var h := new Holder();\n"
        "    h.r := b;\n"
        "    var f: string? := h.r?.ReadLine();\n"
        "    Console.WriteLine(f ?? \"none\");\n"
        "    var nul: TextReader? := null;\n"
        "    Console.WriteLine(Util.Line(nul));\n"
        "    Console.WriteLine(Util.Line(b));\n"),
        "one\ntwo\nthree\n");
    BEZEL_EXPECT_TRUE(o.compiled);
    BEZEL_EXPECT_EQ(o.exitCode, 0);
    BEZEL_EXPECT_EQ(o.stdoutText, std::string("one\ntwo\nnone\nthree\n"));
    expectNoLeak(o);
}

// Base-green control: a null receiver reads nothing (the null edge was already
// right on r30-c1) and the input is untouched for the following `.` read.
BEZEL_TEST(textreader_nullcond_9812, null_receiver_reads_nothing_control_7_5) {
    auto o = runWithStdin(mainWith("",
        "    var n: TextReader? := null;\n"
        "    var l: string? := n?.ReadLine();\n"
        "    Console.WriteLine(l ?? \"none\");\n"
        "    var c: int? := n?.Read();\n"
        "    Console.WriteLine(c ?? -9);\n"
        "    var m: string? := a.ReadLine();\n"
        "    Console.WriteLine(m ?? \"EOF\");\n"),
        "one\n");
    BEZEL_EXPECT_TRUE(o.compiled);
    BEZEL_EXPECT_EQ(o.exitCode, 0);
    BEZEL_EXPECT_EQ(o.stdoutText, std::string("none\n-9\none\n"));
    expectNoLeak(o);
}

// Encoding?: GetByteCount and GetBytes over a present receiver (a parameter, a
// field, a local) and a null one, with `??`. "h" + e-acute + "llo" is 6 UTF-8
// bytes, 12 UTF-16 bytes.
BEZEL_TEST(encoding_nullcond_9812, get_byte_count_and_get_bytes_3_2) {
    auto o = runWithStdin(mainWith(
        "class Holder\n"
        "  public e: Encoding? := null;\n"
        "end Holder;\n"
        "class Util\n"
        "  public static method Pick(i: int): Encoding?\n"
        "    if i = 0 then return Encoding.UTF8; end;\n"
        "    if i = 1 then return Encoding.UTF16; end;\n"
        "    return null;\n"
        "  end Pick;\n"
        "  public static method Count(e: Encoding?): int\n"
        "    var n: int? := e?.GetByteCount(\"h\xc3\xa9llo\");\n"
        "    return n ?? -1;\n"
        "  end Count;\n"
        "end Util;\n",
        "    var e0: Encoding? := Util.Pick(0);\n"
        "    var e1: Encoding? := Util.Pick(1);\n"
        "    var e2: Encoding? := Util.Pick(2);\n"
        "    Console.WriteLine(Util.Count(e0));\n"
        "    Console.WriteLine(Util.Count(e1));\n"
        "    Console.WriteLine(Util.Count(e2));\n"
        "    var h := new Holder();\n"
        "    h.e := Util.Pick(0);\n"
        "    var fc: int? := h.e?.GetByteCount(\"hello\");\n"
        "    Console.WriteLine(fc ?? -1);\n"
        "    for var i in 0..<200 do\n"
        "      var bytes := e0?.GetBytes(\"hello\");\n"
        "      if bytes <> null then\n"
        "        if i = 0 then Console.WriteLine(bytes!.Count); end;\n"
        "        bytes!.Dispose();\n"
        "      end;\n"
        "    end;\n"
        "    var none := e2?.GetBytes(\"hello\");\n"
        "    if none = null then Console.WriteLine(\"null\"); end;\n"),
        "");
    BEZEL_EXPECT_TRUE(o.compiled);
    BEZEL_EXPECT_EQ(o.exitCode, 0);
    BEZEL_EXPECT_EQ(o.stdoutText, std::string("6\n10\n-1\n5\n5\nnull\n"));
    expectNoLeak(o);
}

// GetString through `?.`. The returned string is NOT leak-checked here: the
// `.` spelling `e.GetString(bytes)` leaks its result identically (measured on
// r30-c1, a separate defect from #9812), so this row pins the VALUE only.
BEZEL_TEST(encoding_nullcond_9812, get_string_3_2) {
    auto r = runAot(
        "module P; import System.Text;\n"
        "public class Program\n"
        "  static method Pick(i: int): Encoding?\n"
        "    if i = 0 then return Encoding.UTF8; end;\n"
        "    return null;\n"
        "  end Pick;\n"
        "  public static method Main(): int\n"
        "    var e0: Encoding? := Pick(0);\n"
        "    var e1: Encoding? := Pick(1);\n"
        "    var src := Encoding.UTF8.GetBytes(\"abc\");\n"
        "    var s: string? := e0?.GetString(src);\n"
        "    var sn: string? := e1?.GetString(src);\n"
        "    Console.WriteLine((s ?? \"none\") + \" \" + (sn ?? \"none\"));\n"
        "    src.Dispose();\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("abc none\n"));
}
