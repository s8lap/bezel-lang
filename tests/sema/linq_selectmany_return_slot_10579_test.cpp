// fix #10579 (stdlib §5 / §27.3 / §14.5 phase 2 / §5.1, v0.361): the
// stdlib §5 operator's callback's RETURN slot is judged against the
// operator's DECLARED formal — and `SelectMany`'s selector's return slot is
// FIXED to `IEnumerable<U>` by stdlib §5.
//
// THE DEFECT. The §5 operators carry NO MethodDecl and NO MethodSymbol (the
// compiler provides them), so §22.5's `checkArgsAgainstParams` never ran for
// them and their DECLARED formals were never read. The #10572 arm added the
// PARAMETER slot to the house check — but the house check SKIPS the slot
// comparison for a FRESH LAMBDA (`skipShapeCheck`: "a fresh lambda's
// param/return SHAPES stay target-typed"), because a target-typed lambda
// takes its shape FROM the target. A §5 operator's callback is NOT
// target-typed: no target function type ever reached the lambda, so its
// return type was INFERRED from its body — and the `IEnumerable<U>` the
// operator DECLARES was never compared with it.
//
// MEASURED on this branch's base (issue #10579's repro, verbatim):
//
//   var a: Array<int> := [3, 1, 2];
//   using var b := a.SelectMany(lambda(x: int) => 5);
//
// compiled with NO diagnostic (rc=0) and the program died with SIGSEGV
// (rc=139) on the first enumeration — the flatten trampoline calls the
// selector through a `ptr`-returning prototype and casts the returned `i32`
// to a `bz_lazy_t*`.
//
// THE RULE. stdlib §5 declares the selector's return slot:
// `public method SelectMany<U>(selector: (T) -> IEnumerable<U>): IEnumerable<U>;`
// — U is still FREE, so §14.5 phase 2's UNIFICATION binds it: "the lambda's
// inferred return type then unifies against the function type's return
// position, binding type parameters still free"; §14.5 phase 1's rule for a
// constructed type: "a constructed parameter type `G<P1, …, Pn>` unifies
// component-wise and invariantly against an argument of the same generic
// type, or against the unique instantiation of `G` that the argument's type
// implements or extends … an argument whose type reaches no instantiation of
// `G` makes the candidate inapplicable". So the selector's return type must
// REACH an `IEnumerable` instantiation (stdlib §4.12) — the shared
// recognizer `linqSourceElementType` answers exactly that question — and an
// `int` reaches none, so U stays unbound and the call is inapplicable: a
// compile error at the argument, not a runtime crash.
//
// THE ROWS. The issue's own repro (the lambda spelling), the
// METHOD-REFERENCE spelling of the same defect, and THE BOUNDARY CONTROL —
// the issue's shape in its ADMITTED form, still flattening, with nothing
// leaking over 200 iterations. The boundary control is the check a
// conformance corpus case cannot express (an ASan/LSan leg over a loop), so
// it is a gtest row; it is RED under a plausible wrong fix — one that
// refuses a selector returning anything but a LAZY inner, or one that judges
// the selector's return slot against the ELEMENT type instead of the
// declared `IEnumerable<U>` slot — because then the program does not compile
// at all and the row's `ran` oracle fails.
//
// NOT A ROW HERE: the issue's `string` arm (`a.SelectMany(lambda(x: int) =>
// "s")`). A `string` IS an `IEnumerable<char>` — stdlib §4.12 declares the
// interface, and stdlib §9.6 declares `public class String: IEnumerable<char>`
// — so §14.5 phase 1's unification binds U to `char` and the program is
// WELL-TYPED: its SIGSEGV is a CODEGEN defect (the flatten trampoline calls
// the selector through a `ptr`-returning prototype and casts a `string` to a
// `bz_lazy_t*`), not a sema one, and refusing it in sema would reject a
// program the spec admits.
//
// The ADMITTING TWINS — the selectors the §5 formal admits (the `Array<int>`
// inner, the lazy inner, the `Range<int>` inner, the grouping) — are
// base-green controls, so they are NOT gtest rows: they are left for the
// conformance corpus under `<scratch>/probes/corpus-candidates/`, with the
// deciding sentences.
//
// THE INNER SEQUENCE OF THE BOUNDARY CONTROL IS A BORROWED NAMED ARRAY, not a
// fresh collection: a `SelectMany` selector that returns a FRESH collection
// leaks it (#7184, open) — the borrowing shape is the leak-free admitted
// form.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"         // runAot / runAotChecked
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

const bezel::Diagnostic* findDiag(const bezel::test::JitResult& r,
                                  const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(needle) != std::string::npos) return &d;
    return nullptr;
}

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// §27.3's return-slot rule as the §5 callback check reports it — the house
// sentence for a callback whose return type does not agree with the
// operator's declared return slot, with the stdlib §5 parameter name and the
// operator's own name.
std::string returnSlotNeedle(const char* param, const char* op,
                             const char* returnType) {
    return std::string("the argument `") + param + "` to call to `" + op +
           "` has a return type `" + returnType +
           "` that does not agree with the target function type's return slot";
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// ---------------------------------------------------------------------------
// REJECT 1/2 — `SelectMany` (stdlib §5: `public method SelectMany<U>(selector:
// (T) -> IEnumerable<U>): IEnumerable<U>;`). THE ISSUE'S OWN REPRO, verbatim:
// on the base it compiled clean and the program SEGFAULTED (rc=139).
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_selectmany_return_slot_10579,
           selectmany_int_selector_rejected_spec_27_3) {
    auto r = runAot(R"(module M;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    using var b := a.SelectMany(lambda(x: int) => 5);
    for var s in b do
      Console.WriteLine(s);
    end for;
    return 0;
  end Main;
end Program;
)");
    const auto* d =
        findDiag(r, returnSlotNeedle("selector", "SelectMany", "int"));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 2/2 — the METHOD-REFERENCE spelling of the same defect: a formed
// value's return slot is judged as a value's slot under §27.1.1's return
// bullet, and §14.5 phase 1's unification binds U from the formed type's own
// return type — which reaches no `IEnumerable` instantiation here.
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_selectmany_return_slot_10579,
           selectmany_int_method_reference_rejected_spec_27_1_1) {
    auto r = runAot(R"(module M;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    using var b := a.SelectMany(SelectMany_10579_Selector);
    for var s in b do
      Console.WriteLine(s);
    end for;
    return 0;
  end Main;
  public static method SelectMany_10579_Selector(x: int): int
    return x;
  end SelectMany_10579_Selector;
end Program;
)");
    const auto* d =
        findDiag(r, returnSlotNeedle("selector", "SelectMany", "int"));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// THE BOUNDARY CONTROL: the issue's shape in its ADMITTED form — the
// `SelectMany` selector the formal declares — still flattens, and the
// materialized array is released at every scope end (no leak over 200
// iterations).
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_selectmany_return_slot_10579,
           admitted_selectmany_flattens_and_leaks_nothing) {
    auto r = runAotChecked(R"(module M;
public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0..<200 do
      total += Step();
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
  public static method Step(): int
    var a: Array<int> := [3, 1, 2];
    using var names: Array<int> := [7, 8];
    using var b := a.SelectMany(lambda(k: int) => names).ToArray();
    return b[0] + b[1];
  end Step;
end Program;
)");
    // 200 iterations of [3, 1, 2] flattened over [7, 8] -> [7, 8, 7, 8];
    // b[0] + b[1] = 15.
    didNotCrash(r, 0, "3000\n");
    assertNoLeak(r);
}
