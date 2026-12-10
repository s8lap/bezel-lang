// Regression test for issue #10518 — the POSTFIX-`!` (null-forgiving) spelling
// of a DECLARED stdlib §7.4 member on the built-in console stream was
// DROPPED, and — where the `.` spelling REFUSES a shape — silently ACCEPTED.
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
// §7.8 (v0.361) — the postfix-`!` (null-forgiving) operator — says: "`x!`
// asserts non-nullness. If `x` is null at runtime, `NullReferenceException` is
// raised. The result is the non-nullable form of the expression." and §26.5
// rule 2 (v0.361) reads the member of a postfix-`!` receiver "at its
// underlying non-nullable type (§7.5, §7.8)".
//
// ⇒ `Console.Out!.WriteLine(x)` is the SAME access as
// `Console.Out.WriteLine(x)`: the two spellings of ONE member may not
// disagree about whether the member is PERFORMED, nor about whether the call
// is ADMITTED. That is the same rule the `?.` spelling obeys (§7.5) — the
// `.` / `?.` / `!` spellings of ONE member are one access.
//
// THE REPRO. The issue's own program:
//
//     module P;
//     public class Program
//       public static method Main()
//         Console.Out!.WriteLine("D");
//         Console.WriteLine("after");
//       end Main;
//     end Program;
//
// MEASURED on the base (r30-c1 @ 7015bada8): the program COMPILED, exited 0,
// and printed only
//
//     after
//
// — the `D` line is NEVER written. The byte-identical `.` spelling of the
// same member on the same receiver DOES write it.
//
// WHY. The built-in console stream property read (`Console.Out`) is left
// UNTYPED outside a call-argument position (stdlib §2.1's rule — sema's
// `consoleStreamArgumentType`), so the console's own dispatch is SYNTACTIC:
// the `.` spelling's lowering recognises the receiver by its SHAPE
// (`Emitter::tryLowerConsoleCall` → `syntacticConsoleWriterFd`), and sema's
// admission check recognises it by its SHAPE too (`ExprTypecheck_Calls.cpp`'s
// console `Write` / `WriteLine` check).
//
// The postfix-`!` spelling WRAPS that shape: `Console.Out!` is a
// `ast::PostfixBangExpr` whose operand is the `Console.Out` member access,
// so the receiver node the shape-recognition sees is the WRAPPER, not the
// property read — and the recognition failed.
//
// Sema's OWN console-stream member check already unwraps the wrapper for
// exactly this reason (`consoleStreamDeclaredType`,
// `src/sema/ExprTypecheck_Exprs.cpp`: "THE POSTFIX-`!` WRAPPER IS
// TRANSPARENT … so `Console.In!.Bogus()` is the SAME access as
// `Console.In.Bogus()`"), which is why an UNDECLARED member under the `!`
// spelling is refused today. The admission check and the lowering did not.
//
// THE ADMISSION HALF. With the perform half alone, the `!` spelling would be
// WORSE than the base: `Console.Out!.WriteLine("a", "b")` (a shape stdlib
// §7.4 declares no overload for) and `Console.Out!.WriteLine(null)` (a shape
// §7.4 says has "no applicable `Write`/`WriteLine` overload") were ADMITTED
// where the `.` spelling REFUSES them, and the lowering would have RENDERED
// the `null` argument as the text `null` and WRITTEN it — a wrong answer
// where the `.` spelling refuses. That is exactly #10509's disagreement
// (the `?.` spelling's own instance of it), one spelling over, so the two
// halves land together.
//
// ORACLE. `runAot` / `runAotChecked` — the real AOT path (fork-isolated
// `Driver::compileFile` + clang link + native exec). The rows assert the
// program's EXACT stdout and its exit code, so every one of them is a
// POSITIVE observable: nothing here asserts the absence of a diagnostic.
//
// EVERY ROW IS RED ON THE BASE. On r30-c1 the program compiled, ran, printed
// only `after` and exited 0 — so the stdout assertions fail on the base. The
// two REFUSAL rows are red on the base for the same reason: the base
// ACCEPTED the nullable-argument and the wrong-arity calls and dropped them
// silently. MEASURED, per row, with `--no-results-cache`; see the commit body.
//
// THE `Console.Error` TWIN is NOT a row here: `runAot` captures stdout only,
// so a write to the standard ERROR stream is not observable through this
// oracle (the twin is in `corpus-candidates/`).
//
// THE READER HALF is two rows: the `!` spelling of a DECLARED stdlib §7.4
// reader member (`Console.In!.Read()`) must READ — the same value the `.`
// spelling reads — and the member's TYPE must be the DECLARED one
// (`Console.In!.ReadLine()` is `string?`, so a `string` local cannot take it,
// exactly as the `.` spelling refuses). The reader's receiver recognition
// failed for the same reason the writer's did (the postfix-`!` wrapper is not
// transparent to it), and the reader's member typing failed with it: on the
// base the `!` spelling's reader call was UNTYPED, so its result was dynamic
// and was reinterpreted into whatever the program declared.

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

// The issue's literal repro — `Console.Out!.WriteLine("D");` in STATEMENT
// position, followed by a `Console.WriteLine("after")` that marks the point
// the dropped write would have reached.
const char* kIssueRepro = R"BZL(
module P;
public class Program
  public static method Main()
    Console.Out!.WriteLine("D");
    Console.WriteLine("after");
  end Main;
end Program;
)BZL";

// The SAME access, 200 times. The receiver is a `static readonly property` of
// the NON-NULLABLE type `TextWriter`, so it is never null and §7.8's
// assertion never fires: the access always happens, so the loop's stdout is
// 200 written lines. The loop is also the leak probe: a one-shot repro can
// hide under the sanitizer's noise, so the row that asserts "no leak" loops
// the write 200 times.
const char* kLoop200 = R"BZL(
module P;
public class Program
  public static method Main()
    var i: int := 0;
    while i < 200 do
      Console.Out!.WriteLine("D");
      i := i + 1;
    end while;
    Console.WriteLine("after");
  end Main;
end Program;
)BZL";

// The `Write(value: string)` overload — the member that writes NO terminator
// (stdlib §7.4: "its `Write` members write no terminator"). The `.` spelling
// of it prints `W` and NO newline, so the `!` spelling must write the same
// bytes at the same place.
const char* kWriteNoTerminator = R"BZL(
module P;
public class Program
  public static method Main()
    Console.Out!.Write("W");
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
    Console.Out!.WriteLine();
    Console.WriteLine("after");
  end Main;
end Program;
)BZL";

// The WRONG-ARITY shape. stdlib §7.4 declares `WriteLine()` and
// `WriteLine(value)` — so a two-argument call names no overload, and the `!`
// spelling REFUSES it, exactly as the `.` spelling does.
const char* kTwoArguments = R"BZL(
module P;
public class Program
  public static method Main()
    Console.Out!.WriteLine("a", "b");
    Console.WriteLine("after");
  end Main;
end Program;
)BZL";

// The NULLABLE-argument shape. stdlib §7.4: "a `null` argument has no
// applicable `Write`/`WriteLine` overload, as there" — so the `!` spelling
// REFUSES it, exactly as the `.` spelling does.
const char* kNullArgument = R"BZL(
module P;
public class Program
  public static method Main()
    Console.Out!.WriteLine(null);
    Console.WriteLine("after");
  end Main;
end Program;
)BZL";

// The READER twin — `Console.In!.Read()`. stdlib §7.4 declares
// `public abstract method Read(): int;` on the abstract `TextReader` — the
// next code point, and -1 at EOF. The AOT harness redirects stdin to
// /dev/null (so a read gets EOF, never blocks), so the value the `.` spelling
// produces here is -1 — and the `!` spelling must produce the SAME value.
//
// On the base the `!` spelling's call was DROPPED, so the local was degraded
// to 0 and the program printed `0`.
const char* kReadAtEof = R"BZL(
module P;
public class Program
  public static method Main()
    var n: int := Console.In!.Read();
    Console.WriteLine(n);
  end Main;
end Program;
)BZL";

// The READER twin's TYPING — `Console.In!.ReadLine()`. stdlib §7.4 declares
// `public abstract method ReadLine(): string?;` — NULL at EOF — so the
// result is NULLABLE, and a `string` local cannot take it. The `.` spelling
// REFUSES this shape; so must the `!` spelling.
//
// On the base the `!` spelling's call was UNTYPED (the member's declared type
// was never assigned), so the whole call was untyped too and this program
// COMPILED — the `!` spelling's result was dynamic, and a dynamic result was
// reinterpreted into whatever the program declared.
const char* kReadLineToString = R"BZL(
module P;
public class Program
  public static method Main()
    var s: string := Console.In!.ReadLine();
    Console.WriteLine(s);
  end Main;
end Program;
)BZL";

// The stdout the issue's repro must produce: the written line, then the
// marker line. `Console.WriteLine` terminates with `Environment.NewLine`
// (stdlib §2.1 / §2.4), which is LF on this platform.
std::string expectedIssueRepro() { return "D\nafter\n"; }

// The stdout the 200-iteration loop must produce.
std::string expectedLoop200() {
    std::string out;
    for (int i = 0; i < 200; ++i) out += "D\n";
    out += "after\n";
    return out;
}

// The `Write` overload writes NO terminator, so the marker line follows the
// written text directly.
std::string expectedWriteNoTerminator() { return "Wafter\n"; }

// The no-argument `WriteLine()` writes the terminator alone.
std::string expectedWriteLineNoArg() { return "\nafter\n"; }

// stdlib §7.4: `Read(): int` — the next code point, -1 at EOF. The AOT
// harness gives the program an EOF on stdin.
std::string expectedReadAtEof() { return "-1\n"; }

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
// §7.8: "`x!` asserts non-nullness … The result is the non-nullable form of
// the expression." and §26.5 rule 2: the member of a postfix-`!` receiver is
// read "at its underlying non-nullable type". So `Console.Out!` IS
// `Console.Out` — a non-nullable `TextWriter` — and `Console.Out!
// .WriteLine("D")` is the SAME access as `Console.Out.WriteLine("D")`: the
// line IS written.
//
// On the base the program printed `after` and nothing else.
BEZEL_TEST(console_stream_nullcond_bang_member_10518,
           null_forgiving_declared_member_on_console_out_is_performed_7_8) {
    auto r = runAot(kIssueRepro);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expectedIssueRepro());
}

// ── The 200-iteration loop (the leak probe) ─────────────────────────────────
//
// The same access, 200 times: the stdout is 200 written lines and the
// marker. Run under the CHECKED oracle, so the generated code carries the
// AddressSanitizer and LeakSanitizer checks it at exit — a leak in the `!`
// spelling's own path would show here.
BEZEL_TEST(console_stream_nullcond_bang_member_10518,
           null_forgiving_declared_member_on_console_out_is_performed_200_times_7_8) {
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
// terminator." The `!` spelling writes the same bytes the `.` spelling
// writes.
BEZEL_TEST(console_stream_nullcond_bang_member_10518,
           null_forgiving_write_overload_on_console_out_writes_no_terminator_7_4) {
    auto r = runAot(kWriteNoTerminator);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expectedWriteNoTerminator());
}

// ── The no-argument `WriteLine()` overload ─────────────────────────────────
//
// stdlib §7.4: the no-argument form writes the terminator alone.
BEZEL_TEST(console_stream_nullcond_bang_member_10518,
           null_forgiving_writeline_no_argument_overload_on_console_out_7_4) {
    auto r = runAot(kWriteLineNoArg);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expectedWriteLineNoArg());
}

// ── The WRONG-ARITY shape is REFUSED, as the `.` spelling refuses it ────────
//
// stdlib §7.4 declares `WriteLine()` and `WriteLine(value)` only, so a
// two-argument call names no overload — and the `!` spelling says so, in the
// SAME words the `.` spelling uses.
//
// On the base this program COMPILED, ran, printed `after` and exited 0 — the
// call was silently dropped.
BEZEL_TEST(console_stream_nullcond_bang_member_10518,
           null_forgiving_wrong_arity_on_console_out_is_refused_7_4) {
    auto r = runAot(kTwoArguments);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "Console.WriteLine has no overload that accepts 2 argument(s)"));
}

// ── The NULLABLE-argument shape is REFUSED, as the `.` spelling refuses it ──
//
// stdlib §7.4: "a `null` argument has no applicable `Write`/`WriteLine`
// overload, as there" — so the `!` spelling names no overload and the call
// is a compile error, EXACTLY as the `.` spelling's is.
//
// On the base this program COMPILED, ran, printed `after` and exited 0 — the
// call was silently dropped, and (with the lowering alone) the null argument
// would have been rendered as the text "null" and WRITTEN.
BEZEL_TEST(console_stream_nullcond_bang_member_10518,
           null_forgiving_null_argument_on_console_out_is_refused_7_4) {
    auto r = runAot(kNullArgument);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the argument to `Console.Out.WriteLine` is nullable but the "
           "target type is non-nullable (§7)"));
}

// ── The READER twin — the `!` spelling reads, as the `.` spelling reads ────
//
// stdlib §2.1 (v0.361) declares, on the built-in `Console`,
//
//     public static readonly property In: TextReader;
//
// and stdlib §7.4 (v0.361) declares `TextReader`'s member surface — among
// them `public abstract method Read(): int;` ("the next code point, -1 at
// EOF"). The AOT harness redirects stdin to /dev/null, so the read is at EOF
// and the value is -1 — the value the `.` spelling produces.
//
// On the base the `!` spelling's call was DROPPED: the local was degraded to
// 0 and the program printed `0`.
BEZEL_TEST(console_stream_nullcond_bang_member_10518,
           null_forgiving_declared_member_on_console_in_is_performed_7_4) {
    auto r = runAot(kReadAtEof);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expectedReadAtEof());
}

// ── The READER twin's TYPING — the `!` spelling's result is the DECLARED ───
//
// stdlib §7.4: `public abstract method ReadLine(): string?;` — NULL at EOF —
// so the result is NULLABLE and a `string` local cannot take it. §26.5 rule 2
// (v0.361) reads the member of a postfix-`!` receiver "at its underlying
// non-nullable type (§7.5, §7.8)", so the member's type is the DECLARED one
// — `string?` — exactly as the `.` spelling's is.
//
// On the base the member's type was never assigned for the `!` spelling, so
// the call was UNTYPED and this program COMPILED.
BEZEL_TEST(console_stream_nullcond_bang_member_10518,
           null_forgiving_reader_member_on_console_in_has_the_declared_type_7_4) {
    auto r = runAot(kReadLineToString);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the initializer for `s` is nullable but the target type is "
           "non-nullable (§7)"));
}
