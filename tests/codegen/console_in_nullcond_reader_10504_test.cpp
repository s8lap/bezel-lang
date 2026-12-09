// Regression for #10504 — the READER half of #9255: the `?.` spelling of a
// DECLARED stdlib §7.4 member on the built-in console READER was silently
// DROPPED, while the `.` spelling performed it.
//
// THE ISSUE (silent wrong code, stdlib §2.1 / §7.4, §7.5, v0.361). stdlib
// §2.1 (v0.361) declares, on the built-in `Console`,
//
//     public static readonly property In: TextReader;
//
// and stdlib §7.4 (v0.361) declares the reader's member surface:
//
//     public abstract method Read(): int;         // next char as int, or -1
//                                                  //   at EOF
//     public abstract method ReadLine(): string?; // null at EOF
//     public method ReadToEnd(): string;
//
// §7.5 (v0.361): "`x?.M` returns null if `x` is null; otherwise it performs
// the access." — the `?.` spelling PERFORMS the same access the `.` spelling
// does, so the two spellings of ONE member may not disagree about whether
// the access happens.
//
// MEASURED on the base (r30-c1), the issue's own program,
//
//     var s: string? := Console.In?.ReadLine();
//
// compiled, exited 0 and printed `after` — the READ never happened, and the
// local was left DEGRADED behind #2434's note ("lowerLocalDecl's initializer
// expression failed to lower to a value for this local's slot (degraded to a
// zero-initialized value) — #2434"). The byte-identical `.` spelling
// (`Console.In.ReadLine()`) read the line and carried NO diagnostic.
//
// THE WRITER HALF of this family is #9255 (`Console.Out?.WriteLine(x)` wrote
// nothing where `Console.Out.WriteLine(x)` writes), fixed in 28e978c76. This
// file is the READER half.
//
// THE ROWS. The FAIL-WITHOUT block: every row in it is RED on the base and
// GREEN on the tip. The CONTROL block: the rows there pin behaviour that must
// NOT move (they are GREEN on both arms) — and the corpus candidates under
// the lane's probe directory carry the ones a gtest row cannot express.
//
// THE RUNNER. `runAot` opens fd 0 on /dev/null, so a program that READS
// standard input sees EOF and cannot be observed through it; this runner
// compiles through the REAL Driver (the shipping `bezelc` AOT path — the same
// `Driver::compileFile` `runAot` drives), with the generated-code
// AddressSanitizer ON and LeakSanitizer ON, and runs the executable with fd 0
// opened READ-ONLY on a file holding the row's standard input, capturing
// stdout and stderr. The same harness the #9260 / #9812 rows use.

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

namespace {

// ---------------------------------------------------------------------------
// The runner — the REAL AOT path, with fd 0 carrying the row's input and the
// leak oracle armed (the #9260 / #9813 rows' harness).
// ---------------------------------------------------------------------------

struct RunOutcome {
    bool compiled = false;
    int exitCode = -1;
    std::string stdoutText;
    std::string stderrText;
};

const std::filesystem::path& tr10504ScratchDir() {
    return wtScratchDir("wt-tr10504");
}

std::string slurp(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in),
                       std::istreambuf_iterator<char>());
}

RunOutcome runWithStdin(const std::string& source,
                        const std::string& stdinText) {
    auto dir = tr10504ScratchDir();
    std::string stem = unique_stem("bezel_tr10504");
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
// same shape as `expectNoLeak` in the #9260 rows.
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

// The standard input the 200-iteration row reads: 200 lines of "hello\n".
// Every one of the 200 reads gets a line (the newline is stripped by the
// read, so each line is the five characters "hello"), so EVERY read MINTS a
// string — a one-shot leak could hide under the sanitizer's noise, this one
// cannot. The #9260 rows' shape.
const int kIterations = 200;
const char* kLine = "hello\n";

std::string multiLineStdin() {
    std::string s;
    s.reserve(static_cast<std::size_t>(kIterations) * 6);
    for (int k = 0; k < kIterations; ++k) s += kLine;
    return s;
}

// A program that prints what the `?.` spelling read. `kind` is the member
// name; the body differs per member, so the caller supplies the whole
// program.
std::string program(const std::string& body) {
    return "module P;\n"
           "public class Program\n"
           "  public static method Main(): int\n" + body +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

}  // namespace

// ===========================================================================
// THE FAIL-WITHOUT BLOCK — every row RED on the base, GREEN on the tip.
// ===========================================================================

// THE ISSUE'S OWN PROGRAM, verbatim (§2.1 of the issue), with the read's
// RESULT printed so the row observes the access and not only the exit code.
// §7.4's `ReadLine()` returns the line WITHOUT its terminator, so the line is
// "hello" — and the program prints "[hello]".
//
// Base: the read never happens; the local is degraded to a zero behind
// #2434's note, so the program prints "null".
BEZEL_TEST(console_in_nullcond_reader_10504,
           the_in_nullcond_readline_reads_the_line_7_5) {
    auto o = runWithStdin(
        program("    var s: string? := Console.In?.ReadLine();\n"
                "    if s <> null then\n"
                "      Console.WriteLine($\"[{s}]\");\n"
                "    else\n"
                "      Console.WriteLine(\"null\");\n"
                "    end;\n"),
        "hello\nworld\n");
    BEZEL_EXPECT_TRUE(o.compiled);
    BEZEL_EXPECT_EQ(o.exitCode, 0);
    BEZEL_EXPECT_EQ(o.stdoutText, std::string("[hello]\n"));
    expectNoLeak(o);
}

// THE SIBLING MEMBER. §7.4's `Read(): int` is "next char as int, or -1 at
// EOF" — the code point of 'h' is 104.
//
// Base: the read never happens; the local is degraded to a zero, so the
// `?? -9` fallback answers "-9".
BEZEL_TEST(console_in_nullcond_reader_10504,
           the_in_nullcond_read_reads_the_next_code_point_7_5) {
    auto o = runWithStdin(
        program("    var c: int? := Console.In?.Read();\n"
                "    Console.WriteLine((c ?? -9).ToString());\n"),
        "hello\n");
    BEZEL_EXPECT_TRUE(o.compiled);
    BEZEL_EXPECT_EQ(o.exitCode, 0);
    BEZEL_EXPECT_EQ(o.stdoutText, std::string("104\n"));
    expectNoLeak(o);
}

// §7.4's THIRD member: `ReadToEnd(): string` — the rest of the standard
// input.
//
// Base: the read never happens; the local is degraded to a zero, so the
// `?? ""` fallback answers the empty string and the length is 0.
BEZEL_TEST(console_in_nullcond_reader_10504,
           the_in_nullcond_readtoend_reads_the_rest_7_5) {
    auto o = runWithStdin(
        program("    var rest := Console.In?.ReadToEnd() ?? \"\";\n"
                "    Console.WriteLine(rest.Length.ToString());\n"),
        "hello\nworld\n");
    BEZEL_EXPECT_TRUE(o.compiled);
    BEZEL_EXPECT_EQ(o.exitCode, 0);
    BEZEL_EXPECT_EQ(o.stdoutText, std::string("12\n"));
    expectNoLeak(o);
}

// THE TYPE OF THE `?.` EXPRESSION — §7.5 (v0.361): "The result type is
// always nullable." The local is declared with `var`, so it INFERRS the
// `?.` expression's type (§21.1) — and the `??` fallback (§7.7) admits only
// a NULLABLE left operand, so the row is a compile error unless the `?.`
// expression's type is `string?`.
//
// Base: the `?.` expression is UNTYPED (the built-in console stream property
// read is left untyped outside a call-argument position — stdlib §2.1's
// rule), so the `??` has no type to work on and the program does not compile.
BEZEL_TEST(console_in_nullcond_reader_10504,
           the_in_nullcond_readline_types_a_nullable_string_7_5) {
    auto o = runWithStdin(
        program("    var s := Console.In?.ReadLine();\n"
                "    Console.WriteLine(s ?? \"none\");\n"),
        "hello\nworld\n");
    BEZEL_EXPECT_TRUE(o.compiled);
    BEZEL_EXPECT_EQ(o.exitCode, 0);
    BEZEL_EXPECT_EQ(o.stdoutText, std::string("hello\n"));
    expectNoLeak(o);
}

// THE SAME for the VALUE-typed member. §7.4's `Read(): int` is a value
// member, so §7.5's lift makes the `?.` expression's type `int?` — and the
// `??` fallback admits only a nullable left operand, so the row is a compile
// error unless the type is `int?`.
//
// Base: the `?.` expression is UNTYPED, so the program does not compile.
BEZEL_TEST(console_in_nullcond_reader_10504,
           the_in_nullcond_read_types_a_nullable_int_7_5) {
    auto o = runWithStdin(
        program("    var c := Console.In?.Read();\n"
                "    Console.WriteLine((c ?? -9).ToString());\n"),
        "hello\n");
    BEZEL_EXPECT_TRUE(o.compiled);
    BEZEL_EXPECT_EQ(o.exitCode, 0);
    BEZEL_EXPECT_EQ(o.stdoutText, std::string("104\n"));
    expectNoLeak(o);
}

// 200 READS, 200 MINTED LINES, 200 RELEASES. The producer's +1 is the
// reader's own reference (§4.6 / §28.3 / §28.9), so every line the reader
// mints must be given back exactly once — the `?.` spelling's twin of the
// #9199 / #9260 producer arms. The stdout (1000 = 200 reads × 5 characters)
// is the fail-without half: on the base the loop read NOTHING, so the total
// was 0. The leak oracle is the other half: a fix that lowers the read but
// forgets the producer arm leaks 200 headers + 200 data buffers.
//
// This row is the suite's ONE boundary control (lane contract §7): the
// conformance corpus runner supplies an EMPTY stdin and has no leak oracle,
// so neither the 200-iteration loop nor the leak check can be expressed
// there. It is RED under a plausible wrong fix — one that lowers the `?.`
// read but leaves the `isPlusOneStringProducer` arm out.
BEZEL_TEST(console_in_nullcond_reader_10504,
           the_in_nullcond_readline_loop_releases_every_line_4_6) {
    auto o = runWithStdin(
        program("    var total := 0;\n"
                "    var i := 0;\n"
                "    while i < 200 do\n"
                "      var l: string? := Console.In?.ReadLine();\n"
                "      if l <> null then total := total + l.Length; end;\n"
                "      i := i + 1;\n"
                "    end;\n"
                "    Console.WriteLine(total.ToString());\n"),
        multiLineStdin());
    BEZEL_EXPECT_TRUE(o.compiled);
    BEZEL_EXPECT_EQ(o.exitCode, 0);
    BEZEL_EXPECT_EQ(o.stdoutText, std::string("1000\n"));
    expectNoLeak(o);
}
