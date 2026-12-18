// Regression test for issue #10509 — the NULL-CONDITIONAL (`?.`) spelling of the
// built-in console writer's `Write` / `WriteLine` was ADMITTED where the `.`
// spelling REFUSES it.
//
// THE RULE. spec §7.5 (v0.363): "`x?.M` returns null if `x` is null; otherwise
// it performs the access." The `?.` spelling PERFORMS the same access the `.`
// spelling performs, so the two spellings of ONE member may not disagree about
// whether the call is ADMITTED.
//
// THE MEMBERS. stdlib §2.1 (v0.363) declares, on the built-in `Console`,
//
//     public static method Write(value: string);
//     public static method Write(value: Object);
//     public static method WriteLine();
//     public static method WriteLine(value: string);
//     public static method WriteLine(value: Object);
//     public static readonly property In: TextReader;
//     public static readonly property Out: TextWriter;
//     public static readonly property Error: TextWriter;
//
// and stdlib §7.4 (v0.363) declares `TextWriter`'s writer surface — the surface
// of the `Console.Out` / `Console.Error` instances, which stdlib §2.1 says
// outright: "`Console.Write` and `Console.WriteLine` ARE `Console.Out.Write` and
// `Console.Out.WriteLine`: one destination". So a `TextWriter`-typed receiver
// spells the SAME member the console does.
//
// THE CELL #9255 CLOSED, AND THE CELL THIS FILE PINS.
//
//   * The SYNTACTIC receiver (`Console.Out?.WriteLine("a", "b")`) — the issue's
//     own repro — reaches the console's own admission check since #9255
//     (commit da58176ec), so it is REFUSED with the `.` spelling's own words.
//     Pinned here as a CONTROL row, so the family's rule is pinned at BOTH
//     receivers.
//   * The `TextWriter`-TYPED receiver (`var w: TextWriter := Console.Out;`)
//     did NOT: the `?.` spelling reached NONE of that receiver's own checks, so
//     `w?.WriteLine("a", "b")` was ADMITTED and the call SILENTLY DROPPED,
//     `w?.WriteLine(span)` was ADMITTED and BOXED a borrow-holding value
//     (spec §9.7), and `w?.WriteLine(bx.V)` was ADMITTED and BOXED a move-only
//     value (spec §35.8) — where the `.` spelling REFUSES all three.
//
// MEASURED on the base (r30-c1 @ 211b5cd43), with `build/bezelc`:
//
//   w?.WriteLine("a", "b")   COMPILED, ran, printed NOTHING, exited 0
//   w.WriteLine("a", "b")    REFUSED ("`WriteLine` on built-in type `TextWriter`
//                             produced no value, and no dispatch arm emitted any
//                             code for this call")
//   w?.WriteLine(span)       COMPILED, ran, printed the span's `ToString()`
//                             ("Span(Buffer: OwningBuffer, Start: 0, Length: 4)")
//   w.WriteLine(span)        REFUSED ("... a borrow-bearing type, and may not be
//                             converted to `Object`")
//   w?.WriteLine(bx.V)       COMPILED, ran, printed an EMPTY line
//   w.WriteLine(bx.V)        REFUSED ("... an owning-classified choice — a
//                             move-only value type, which §8.6 says cannot be
//                             boxed")
//
// ORACLE. `runAot` / `runAotChecked` — the real AOT path (fork-isolated
// `Driver::compileFile` + clang link + native exec). The refusal rows assert
// that the program did NOT run and that the diagnostic says the rule; the
// admitted rows assert the program's EXACT stdout and its exit code.
//
// EVERY ROW MARKED "RED ON THE BASE" IS RED ON THE BASE: the base ACCEPTED
// those calls, so the program RAN and the "did not run" assertion failed. The
// three CONTROL rows are green on the base by design — they pin the cell
// #9255 closed and the two legal calls the fix must not refuse.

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

// The WRONG-ARITY shape at a `TextWriter`-typed receiver. stdlib §7.4 declares
// `WriteLine()` and `WriteLine(value)` — so a two-argument call names no
// overload, and the `?.` spelling REFUSES it, exactly as the `.` spelling does.
const char* kWrongArity = R"BZL(
module P;
public class Program
  public static method Main()
    var w: TextWriter := Console.Out;
    w?.WriteLine("a", "b");
    Console.WriteLine("after");
  end Main;
end Program;
)BZL";

// The `Write` member with NO argument: stdlib §7.4 declares `Write(value)` and
// `Write(value: char)` only — so the no-argument call names no overload.
const char* kWriteNoArgument = R"BZL(
module P;
public class Program
  public static method Main()
    var w: TextWriter := Console.Out;
    w?.Write();
    Console.WriteLine("after");
  end Main;
end Program;
)BZL";

// A BORROW-BEARING argument (a span) at the `Object` parameter. spec §9.7: "A
// value that holds borrows may not reach a borrow-erasing position" — and the
// `Object` parameter of `TextWriter.WriteLine` is one (stdlib §7.4), exactly as
// `Console.WriteLine`'s is (spec §9.7's own short list).
const char* kBorrowBearing = R"BZL(
module P;
public class Program
  public static method Main()
    using var buf := new OwningBuffer<int>(4);
    var s := buf.AsSpan();
    var w: TextWriter := Console.Out;
    w?.WriteLine(s);
    Console.WriteLine("after");
  end Main;
end Program;
)BZL";

// A MOVE-ONLY argument (an owning choice) at the `Object` parameter. spec
// §35.8 / §8.6: an owning choice cannot be boxed, so the conversion is a
// compile error at the conversion site.
const char* kMoveOnly = R"BZL(
module P;
class Res public constructor() end constructor; end Res;
choice OC Text(owned r: Res), Empty; end OC;
class Bx public owned V: OC := OC.Empty; end Bx;
public class Program
  public static method Main()
    var bx := new Bx();
    var w: TextWriter := Console.Out;
    w?.WriteLine(bx.V);
    Console.WriteLine("after");
  end Main;
end Program;
)BZL";

// The LEGAL `?.` call at the same receiver — the ADMITTED TWIN the fix must not
// refuse: stdlib §7.4's `WriteLine(value: string)`, which writes the argument
// followed by `Environment.NewLine` (stdlib §2.1 / §2.4 — LF on this
// platform).
const char* kAdmittedTwin = R"BZL(
module P;
public class Program
  public static method Main()
    var w: TextWriter := Console.Out;
    w?.WriteLine("NC");
    Console.WriteLine("after");
  end Main;
end Program;
)BZL";

// The same access, 200 times — the leak probe. A one-shot call can hide under
// the sanitizer's noise, so the row that asserts "no leak" loops it.
const char* kAdmittedTwinLoop200 = R"BZL(
module P;
public class Program
  public static method Main()
    var w: TextWriter := Console.Out;
    for var i in 0..<200 do
      w?.WriteLine("NC");
    end for;
    Console.WriteLine("after");
  end Main;
end Program;
)BZL";

// The ISSUE'S LITERAL REPRO — the SYNTACTIC receiver's wrong-arity shape. #9255
// closed this cell; it is pinned here as a control, so the rule is pinned at
// both receivers.
const char* kIssueRepro = R"BZL(
module P;
public class Program
  public static method Main()
    Console.Out?.WriteLine("a", "b");
    Console.WriteLine("after");
  end Main;
end Program;
)BZL";

// The stdout the admitted twin must produce: the written line, then the marker
// line.
std::string expectedAdmittedTwin() { return "NC\nafter\n"; }

// The stdout the 200-iteration loop must produce.
std::string expectedLoop200() {
    std::string out;
    for (int i = 0; i < 200; ++i) out += "NC\n";
    out += "after\n";
    return out;
}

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

// ── The WRONG-ARITY shape is REFUSED, as the `.` spelling refuses it ─────────
//
// stdlib §7.4 declares `WriteLine()` and `WriteLine(value)` only, so a
// two-argument call names no overload — and the `?.` spelling says so, in the
// console's own words (the same words the `.` spelling's syntactic receiver
// uses; there is no second wording for one rule).
//
// On the base this program COMPILED, ran, printed `after` and exited 0 — the
// call was silently dropped.
BEZEL_TEST(textwriter_local_nullcond_10509,
           null_conditional_wrong_arity_at_a_text_writer_receiver_is_refused_7_5) {
    auto r = runAot(kWrongArity);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "Console.WriteLine has no overload that accepts 2 argument(s)"));
}

// ── The `Write` member with NO argument is REFUSED too ──────────────────────
//
// stdlib §7.4 declares `Write(value: string)` and `Write(value: char)` — the
// no-argument call names no overload. The `Write` member is the OTHER console
// member, and it is covered as the `WriteLine` one is.
//
// On the base this program COMPILED, ran, printed `after` and exited 0.
BEZEL_TEST(textwriter_local_nullcond_10509,
           null_conditional_write_with_no_argument_at_a_text_writer_receiver_is_refused_7_5) {
    auto r = runAot(kWriteNoArgument);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "Console.Write has no overload that accepts 0 argument(s)"));
}

// ── The BORROW-BEARING argument is REFUSED, as the `.` spelling refuses it ───
//
// spec §9.7: a value that holds borrows may not reach a borrow-erasing
// position, and `TextWriter.WriteLine`'s `Object` parameter is one (stdlib
// §7.4) — the same position `Console.WriteLine`'s is, which §9.7's own short
// list names.
//
// On the base this program COMPILED, ran and printed the span's `ToString()` —
// a borrow-holding value boxed into the `Object` parameter.
BEZEL_TEST(textwriter_local_nullcond_10509,
           null_conditional_borrow_bearing_argument_at_a_text_writer_receiver_is_refused_9_7) {
    auto r = runAot(kBorrowBearing);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "borrow-erasing"));
}

// ── The MOVE-ONLY argument is REFUSED, as the `.` spelling refuses it ────────
//
// spec §35.8 / §8.6: an owning choice cannot be boxed, so the conversion at
// the `Object` parameter is a compile error at the conversion site.
//
// On the base this program COMPILED, ran and printed an EMPTY line.
BEZEL_TEST(textwriter_local_nullcond_10509,
           null_conditional_move_only_argument_at_a_text_writer_receiver_is_refused_35_8) {
    auto r = runAot(kMoveOnly);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "cannot be boxed"));
}

// ── The ADMITTED TWIN still writes ──────────────────────────────────────────
//
// The legal `?.` call at the same receiver: stdlib §7.4's `WriteLine(value:
// string)` writes the argument followed by `Environment.NewLine`. The fix
// refuses the shapes that name no overload and the shapes whose argument may
// not be boxed; it must not refuse this one.
BEZEL_TEST(textwriter_local_nullcond_10509,
           null_conditional_admitted_twin_at_a_text_writer_receiver_still_writes_7_4) {
    auto r = runAot(kAdmittedTwin);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expectedAdmittedTwin());
}

// ── The ADMITTED TWIN, 200 times, under the CHECKED oracle ─────────────────
//
// The same access, 200 times: the stdout is 200 written lines and the marker.
// Run under the CHECKED oracle, so the generated code carries the
// AddressSanitizer and LeakSanitizer checks it at exit — a leak in the `?.`
// spelling's own path would show here.
BEZEL_TEST(textwriter_local_nullcond_10509,
           null_conditional_admitted_twin_at_a_text_writer_receiver_writes_200_times_without_a_leak_7_4) {
    auto r = runAotChecked(kAdmittedTwinLoop200);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expectedLoop200());
    assertNoLeak(r);
}

// ── The ISSUE'S LITERAL REPRO stays refused (the cell #9255 closed) ──────────
//
// The SYNTACTIC receiver's wrong-arity shape — the issue's own program. It is
// REFUSED with the same console wording the `TextWriter`-typed receiver's `?.`
// spelling now uses, so the ONE rule reads the same at both receivers.
//
// Green on the base by design (this cell was closed by #9255): it is the
// control that pins the family's rule where #9255 put it.
BEZEL_TEST(textwriter_local_nullcond_10509,
           the_issue_literal_repro_at_the_syntactic_receiver_stays_refused_7_4) {
    auto r = runAot(kIssueRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "Console.WriteLine has no overload that accepts 2 argument(s)"));
}
