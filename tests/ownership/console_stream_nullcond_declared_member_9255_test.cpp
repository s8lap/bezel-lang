// Regression test for issue #9255 — the NULL-CONDITIONAL (`?.`) spelling of a
// DECLARED stdlib §7.4 member on the built-in console stream was DROPPED: the
// access performed NOTHING, where the `.` spelling performs it.
//
// THE DEFECT. stdlib §2.1 (v0.361) declares, on the built-in `Console`,
//
//     public static readonly property In: TextReader;
//     public static readonly property Out: TextWriter;
//     public static readonly property Error: TextWriter;
//
// and stdlib §7.4 (v0.361) declares `TextWriter`'s member surface:
//
//     public abstract class TextWriter
//       public abstract method Write(value: string);
//       public abstract method Write(value: char);
//       public method Write(value: Object);
//       public method WriteLine();
//       public method WriteLine(value: string);
//       public method WriteLine(value: Object);
//       public abstract method Flush();
//       destructor;
//     end TextWriter;
//
// §7.5 (v0.361): "`x?.M` returns null if `x` is null; otherwise it performs
// the access." — the `?.` spelling PERFORMS the same access the `.` spelling
// does, so the two spellings of ONE member may not disagree.
//
// THE REPRO. The issue's own program:
//
//     module P;
//     public class Program
//       public static method Main()
//         Console.Out?.WriteLine("NC");
//         Console.WriteLine("after");
//       end Main;
//     end Program;
//
// MEASURED on the base (r30-c1 @ dd0381abb): the program COMPILES, exits 0,
// and prints only
//
//     after
//
// — the `NC` line is NEVER written. The `.` spelling of the same member on
// the same receiver DOES write it (`Console.Out.WriteLine("DOT")` prints
// `DOT` then `after`), so the two spellings of ONE member disagreed about
// whether the member was performed at all.
//
// WHY. The built-in console stream property read (`Console.Out`) is left
// UNTYPED outside a call-argument position (stdlib §2.1's rule — sema's
// `consoleStreamArgumentType`), so `ExprTC::resolveNullCondMember` has NO
// receiver type to resolve against, `lookupMember` never runs, the member is
// never found, and codegen lowers the whole access to NOTHING. The `.`
// spelling has its OWN syntactic lowering for the same receiver
// (`Emitter::tryLowerConsoleCall`), which is why it performs the access.
//
// THE FIX. The `.` spelling's OWN console lowering runs over a synthetic `.`
// call whose receiver is the ORIGINAL `Console.Out` node — the very node the
// `.` spelling hands it — so the two spellings share ONE lowering.
//
// ORACLE. `runAot` / `runAotChecked` — the real AOT path (fork-isolated
// `Driver::compileFile` + clang link + native exec). The rows assert the
// program's EXACT stdout and its exit code, so every one of them is a
// POSITIVE observable: nothing here asserts the absence of a diagnostic.
//
// EVERY ROW IS RED ON THE BASE. On r30-c1 the program compiled, ran, printed
// only `after` and exited 0 — so the stdout assertion fails on the base. The
// two REFUSAL rows are red on the base for the same reason: the base ACCEPTED
// the nullable-argument and the wrong-arity calls and dropped them silently.
// MEASURED, per row, with `--no-results-cache`; see the commit body.
//
// THE `Console.Error` TWIN AND THE UNDECLARED-MEMBER TWIN are NOT rows here:
// `runAot` captures stdout only, so a write to the standard ERROR stream is
// not observable through this oracle (the twin is in `corpus-candidates/`),
// and the refusal of an UNDECLARED member is already pinned by #9223's own
// suite (`tests/ownership/console_stream_nullcond_undeclared_member_9223_test.cpp`).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's literal repro — `Console.Out?.WriteLine("NC");` in STATEMENT
// position, followed by a `Console.WriteLine("after")` that marks the point
// the dropped write would have reached.
const char* kIssueRepro = R"BZL(
module P;
public class Program
  public static method Main()
    Console.Out?.WriteLine("NC");
    Console.WriteLine("after");
  end Main;
end Program;
)BZL";

// The SAME access, 200 times. §7.5's short-circuit is vacuous here — the
// receiver is a `static readonly property` of the NON-NULLABLE type
// `TextWriter`, so it is never null and the access always happens — so the
// loop's stdout is 200 written lines. The loop is also the leak probe: a
// one-shot repro can hide under the sanitizer's noise, so the row that
// asserts "no leak" loops the write 200 times.
const char* kLoop200 = R"BZL(
module P;
public class Program
  public static method Main()
    var i: int := 0;
    while i < 200 do
      Console.Out?.WriteLine("NC");
      i := i + 1;
    end while;
    Console.WriteLine("after");
  end Main;
end Program;
)BZL";

// The `Write(value: string)` overload — the member that writes NO terminator
// (stdlib §7.4: "its `Write` members write no terminator"). The `.` spelling
// of it prints `W` and NO newline, so the `?.` spelling must write the same
// bytes at the same place.
const char* kWriteNoTerminator = R"BZL(
module P;
public class Program
  public static method Main()
    Console.Out?.Write("W");
    Console.WriteLine("after");
  end Main;
end Program;
)BZL";

// The no-argument `WriteLine()` overload — stdlib §7.4's member that writes
// the terminator alone.
const char* kWriteLineNoArg = R"BZL(
module P;
public class Program
  public static method Main()
    Console.Out?.WriteLine();
    Console.WriteLine("after");
  end Main;
end Program;
)BZL";

// The NULLABLE-argument shape. stdlib §7.4: "a `null` argument has no
// applicable `Write`/`WriteLine` overload, as there" — so the `?.` spelling
// REFUSES it, exactly as the `.` spelling does.
const char* kNullArgument = R"BZL(
module P;
public class Program
  public static method Main()
    Console.Out?.WriteLine(null);
    Console.WriteLine("after");
  end Main;
end Program;
)BZL";

// The WRONG-ARITY shape. stdlib §7.4 declares `WriteLine()` and
// `WriteLine(value)` — so a two-argument call names no overload, and the `?.`
// spelling REFUSES it, exactly as the `.` spelling does.
const char* kTwoArguments = R"BZL(
module P;
public class Program
  public static method Main()
    Console.Out?.WriteLine("a", "b");
    Console.WriteLine("after");
  end Main;
end Program;
)BZL";

// The stdout the issue's repro must produce: the written line, then the
// marker line. `Console.WriteLine` terminates with `Environment.NewLine`
// (stdlib §2.1 / §2.4), which is LF on this platform.
std::string expectedIssueRepro() { return "NC\nafter\n"; }

// The stdout the 200-iteration loop must produce.
std::string expectedLoop200() {
    std::string out;
    for (int i = 0; i < 200; ++i) out += "NC\n";
    out += "after\n";
    return out;
}

// The `Write` overload writes NO terminator, so the marker line follows the
// written text directly.
std::string expectedWriteNoTerminator() { return "Wafter\n"; }

// The no-argument `WriteLine()` writes the terminator alone.
std::string expectedWriteLineNoArg() { return "\nafter\n"; }

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) {
        text += d.message;
        text += '\n';
    }
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

}  // namespace

// ── The issue's literal repro ───────────────────────────────────────────────
//
// §7.5: "`x?.M` returns null if `x` is null; otherwise it performs the
// access." The `Console.Out` receiver is never null (stdlib §2.1 declares it
// `static readonly` and of the NON-NULLABLE type `TextWriter`), so the
// access happens and the line IS written — exactly as the `.` spelling
// writes it.
//
// On the base the program printed `after` and nothing else.
BEZEL_TEST(console_stream_nullcond_declared_member_9255,
           null_conditional_declared_member_on_console_out_is_performed_7_5) {
    auto r = runAot(kIssueRepro);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expectedIssueRepro());
}

// ── The 200-iteration loop (the leak probe) ─────────────────────────────────
//
// The same access, 200 times: the stdout is 200 written lines and the
// marker. Run under the CHECKED oracle, so the generated code carries the
// AddressSanitizer and LeakSanitizer checks it at exit — a leak in the
// `?.` spelling's own path would show here.
BEZEL_TEST(console_stream_nullcond_declared_member_9255,
           null_conditional_declared_member_on_console_out_is_performed_200_times_7_5) {
    auto r = runAotChecked(kLoop200);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expectedLoop200());
    assertNoLeak(r);
}

// ── The `Write(value: string)` overload ─────────────────────────────────────
//
// stdlib §7.4: "`TextWriter`'s `WriteLine` members write the argument
// followed by `Environment.NewLine`, and its `Write` members write no
// terminator." The `?.` spelling writes the same bytes the `.` spelling
// writes.
BEZEL_TEST(console_stream_nullcond_declared_member_9255,
           null_conditional_write_overload_on_console_out_writes_no_terminator_7_4) {
    auto r = runAot(kWriteNoTerminator);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expectedWriteNoTerminator());
}

// ── The no-argument `WriteLine()` overload ─────────────────────────────────
//
// stdlib §7.4: the no-argument form writes the terminator alone.
BEZEL_TEST(console_stream_nullcond_declared_member_9255,
           null_conditional_writeline_no_argument_overload_on_console_out_7_4) {
    auto r = runAot(kWriteLineNoArg);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expectedWriteLineNoArg());
}

// ── The NULLABLE-argument shape is REFUSED, as the `.` spelling refuses it ──
//
// stdlib §7.4: "a `null` argument has no applicable `Write`/`WriteLine`
// overload, as there" — so the `?.` spelling names no overload and the call
// is a compile error, EXACTLY as the `.` spelling's is. §7.5: the two
// spellings of ONE member may not disagree.
//
// On the base this program COMPILED, ran, printed `after` and exited 0 —
// the call was silently dropped, and (with the fix's lowering alone) the
// null argument would have been rendered as the text "null" and WRITTEN.
// The refusal is what keeps the two spellings in agreement.
BEZEL_TEST(console_stream_nullcond_declared_member_9255,
           null_conditional_null_argument_on_console_out_is_refused_7_4) {
    auto r = runAot(kNullArgument);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the argument to `Console.Out.WriteLine` is nullable but the "
           "target type is non-nullable (§7)"));
}

// ── The WRONG-ARITY shape is REFUSED, as the `.` spelling refuses it ────────
//
// stdlib §7.4 declares `WriteLine()` and `WriteLine(value)` only, so a
// two-argument call names no overload — and the `?.` spelling says so, in the
// SAME words the `.` spelling uses (§7.5: the two spellings of ONE member may
// not disagree).
//
// On the base this program COMPILED, ran, printed `after` and exited 0 — the
// call was silently dropped.
BEZEL_TEST(console_stream_nullcond_declared_member_9255,
           null_conditional_wrong_arity_on_console_out_is_refused_7_4) {
    auto r = runAot(kTwoArguments);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "Console.WriteLine has no overload that accepts 2 argument(s)"));
}
