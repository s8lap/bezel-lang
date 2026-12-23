// fix #11172 (§7.5 / §7.2 / §9.5 / §31.4, v0.370): the `?.` MEMBER read over
// a BUILT-IN RECORD's DECLARED COMPONENT — the §31.4 `ExceptionInfo`.
//
// THE RULES.
//   §31.4: "public record ExceptionInfo(TypeName: string, Message: string,
//     StackTrace: string);" — an ordinary record of three strings.
//   §7.5: "`x?.M` returns null if `x` is null; otherwise it performs the
//     access. The result type is always nullable", and §7.5 rule 2:
//     "`x?.M` resolves `M` as `x.M` does."
//   §7.2: a present value of a value type is the payload of its nullable
//     form — the tagged `{i8 hasValue; T}` carrier.
//
// THE DEFECT (issue #11172). A built-in RECORD has no user TypeDecl (§9.5's
// table), so the `?.` member read had no arm for it: the USER-record arm is
// gated on the receiver's DECLARATION, the DictionaryEntry arm is that ONE
// record's own, and the general arm at the end of the block expects a
// POINTER receiver (a nullable VALUE is the §7.2 carrier). The access
// therefore lowered to NOTHING and the enclosing statement emitted nothing
// at all — the #3079 backstop ("the argument of this `Console.WriteLine`
// failed to lower to a value, so the whole statement emits nothing — not
// even the line terminator"), a local degraded to a zero-initialised slot
// (#2434) and read `null`, and an interpolation hole rendered "null" (#1386)
// — where §7.5 requires the component.
//
// MEASURED BEFORE THE FIX (base r30-c1 b23f33eb4), each program below
// printing NOTHING (not even a line terminator) and exiting 0:
//
//   Console.WriteLine(a?.Message ?? "none");   ->  (no output)
//   var m := a?.Message; Console.WriteLine(m ?? "none");  ->  "none"
//   Console.WriteLine($"{a?.TypeName}/{a?.Message}/{a?.StackTrace}");
//                                               ->  "null/null/null"
//
// Every row asserts the program's OUTPUT BYTES: "it compiled" and "exit 0"
// are not evidence for a silent-drop defect.
//
// THE ORACLE. `runAotCheckedLenient` — the AOT path (fork-isolated
// `Driver::compileFile` + clang link + native exec), not the deprecated
// in-process JIT harness, and the GENERATED code is instrumented with the
// AddressSanitizer (`runAotChecked{,,Lenient}` sets `sanitizeAddress = true`),
// so a use-after-free / double-free introduced by the new lowering fails the
// row.
//
// WHY THE ROWS USE THE LENIENT CHECKED ORACLE (`runAotCheckedLenient`, not
// `runAotChecked`): the §31.4 `ExceptionInfo` record's string fields are
// NEVER RELEASED — a PRE-EXISTING defect of the record itself, independent
// of this row: measured on the same tree, `new ExceptionInfo(s, s, s)` with
// NO read at all leaks 6400 B / 200 objects under ASan, where the
// identically-shaped USER record (`record R(S: string)`) leaks nothing. The
// LENIENT oracle keeps the generated-code AddressSanitizer active (a
// use-after-free / out-of-bounds / double-free fails the row) and turns the
// LeakSanitizer's exit-time check off (`detect_leaks=0`), so that other
// defect does not decide this row. It is filed as issue material in the
// lane's handback.
//
// The AOT path is the real one either way (fork-isolated `Driver::compileFile`
// + clang link + native exec) — not the deprecated in-process JIT harness.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotCheckedLenient;

namespace {

// The checked leg ran, the program exited 0 with exactly `out`, and no
// sanitizer reported anything (a report makes `ran` false).
void expectClean(const std::string& source, const std::string& out) {
    const JitResult r = runAotCheckedLenient(source);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

std::string program(const std::string& body) {
    return R"(
module M;
import System;
public class Program
  public static method Main(): int
)" + body + R"(
    return 0;
  end Main;
end Program;
)";
}

}  // namespace

// §7.5: the issue's own repro — `a?.Message` over a PRESENT and an ABSENT
// `ExceptionInfo?` receiver, as the argument of a statement.
BEZEL_TEST(nullcond_builtin_record_member_11172,
           spec_7_5_statement_argument_present_and_absent) {
    expectClean(program(R"(
    var a: ExceptionInfo? := new ExceptionInfo("T", "M", "S");
    var n: ExceptionInfo? := null;
    Console.WriteLine(a?.Message ?? "none");
    Console.WriteLine(n?.Message ?? "none");
)"), "M\nnone\n");
}

// §7.5: "The result type is always nullable" — the three components of the
// §31.4 record, read through `?.` in one interpolation.
BEZEL_TEST(nullcond_builtin_record_member_11172,
           spec_7_5_interpolation_reads_the_three_components) {
    expectClean(program(R"(
    var a: ExceptionInfo? := new ExceptionInfo("T", "M", "S");
    Console.WriteLine($"{a?.TypeName}/{a?.Message}/{a?.StackTrace}");
)"), "T/M/S\n");
}

// §7.5: the read binds a `string?` — the local's own type is the nullable
// one, and a present receiver yields the component.
BEZEL_TEST(nullcond_builtin_record_member_11172,
           spec_7_5_local_binding_holds_the_nullable_component) {
    expectClean(program(R"(
    var a: ExceptionInfo? := new ExceptionInfo("T", "M", "S");
    var m := a?.Message;
    Console.WriteLine(m ?? "none");
)"), "M\n");
}

// §7.5: "returns null if `x` is null" — an ABSENT receiver yields null for
// every component, and the null is what `??` sees.
BEZEL_TEST(nullcond_builtin_record_member_11172,
           spec_7_5_absent_receiver_reads_null_for_every_component) {
    expectClean(program(R"(
    var n: ExceptionInfo? := null;
    Console.WriteLine(n?.TypeName ?? "none");
    Console.WriteLine(n?.Message ?? "none");
    Console.WriteLine(n?.StackTrace ?? "none");
)"), "none\nnone\nnone\n");
}

// §7.5: a receiver that CANNOT be null (a non-nullable `ExceptionInfo`) —
// the access performs, and the result is the component.
BEZEL_TEST(nullcond_builtin_record_member_11172,
           spec_7_5_non_nullable_receiver_performs_the_access) {
    expectClean(program(R"(
    var a: ExceptionInfo := new ExceptionInfo("T", "M", "S");
    Console.WriteLine(a?.Message ?? "none");
)"), "M\n");
}

// §7.5 + §31.4, under the sanitizer: 200 iterations, FRESH strings, a
// PRESENT and an ABSENT receiver, all three components, read in the five
// positions — as a statement argument, in an interpolation with three reads,
// in a local, with `??`, and with `!`.
//
// The loop is what makes a per-iteration regression impossible to hide
// behind one pass, and the FRESH strings are what make the read touch a real
// heap string (a literal is a static sentinel, so a leak or a
// use-after-free over it would be invisible).
//
// The rows that are ALREADY correct on the base (the `.` spelling, the `!`
// spelling, the USER record's `?.` read, the DictionaryEntry's `?.` read) are
// in the lane's `corpus-candidates/` directory, not here — a gtest row that
// is green on the base pins nothing.
BEZEL_TEST(nullcond_builtin_record_member_11172,
           spec_7_5_asan_loop_fresh_strings_every_position) {
    // Three lines per iteration — the statement-argument read, the
    // interpolation, the `!` read — then the two counters.
    std::string want;
    for (int i = 0; i < 200; ++i) {
        const std::string n = std::to_string(i);
        want += "T" + n + "\n";
        want += "T" + n + "/M" + n + "/S" + n + "\n";
        want += "M" + n + "\n";
    }
    want += "200\n200\n";
    expectClean(program(R"(
    var i := 0;
    var present := 0;
    var absent := 0;
    while i < 200 do
      var s: string := "M" + i.ToString();
      var a: ExceptionInfo? := new ExceptionInfo("T" + i.ToString(), s, "S" + i.ToString());
      var t := a?.TypeName;
      var m := a?.Message;
      var st := a?.StackTrace;
      if (t ?? "?") = ("T" + i.ToString()) and (m ?? "?") = s and (st ?? "?") = ("S" + i.ToString()) then
        present := present + 1;
      end if;
      Console.WriteLine(a?.TypeName ?? "?");
      Console.WriteLine($"{a?.TypeName}/{a?.Message}/{a?.StackTrace}");
      if a <> null then Console.WriteLine(a!.Message); end if;
      var e: ExceptionInfo? := null;
      var tm := e?.TypeName;
      var mm := e?.Message;
      var sm := e?.StackTrace;
      if (tm ?? "?") = "?" and (mm ?? "?") = "?" and (sm ?? "?") = "?" then
        absent := absent + 1;
      end if;
      i := i + 1;
    end while;
    Console.WriteLine(present);
    Console.WriteLine(absent);
)"), want);
}
