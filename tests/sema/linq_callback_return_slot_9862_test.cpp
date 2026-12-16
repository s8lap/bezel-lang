// fix #9862 (stdlib §5 / §27.3 / §14.5 phase 2 / §5.1 / §27.1.1, v0.361):
// the stdlib §5 operator's callback's RETURN slot is judged against the
// operator's DECLARED formal — and the PREDICATE's return slot is FIXED to
// `bool` by stdlib §5.
//
// THE DEFECT. The §5 operators carry NO MethodDecl and NO MethodSymbol (the
// compiler provides them), so §22.5's `checkArgsAgainstParams` never ran for
// them and their DECLARED formals were never read. The #10572 arm added the
// PARAMETER slot to the house check — but the house check SKIPS the slot
// comparison for a FRESH LAMBDA (`skipShapeCheck`: "a fresh lambda's
// param/return SHAPES stay target-typed"), because a target-typed lambda
// takes its shape FROM the target. A §5 operator's callback is NOT
// target-typed: no target function type ever reached the lambda, so its
// return type was INFERRED from its body — and the `bool` the operator
// DECLARES was never compared with it.
//
// MEASURED on this branch's base (issue #9862's repro, verbatim):
//
//   var names: Array<string> := ["ab", "cde"];
//   var q := names.Where(lambda(s: string) => s.Length);
//
// compiled with NO sema diagnostic (rc=0) and codegen then emitted
// `ret i32 %str.len.i32` in the `bool` trampoline — "Function return type
// does not match operand type of return inst!" and "bezelc: codegen error:
// IR verification failed (malformed IR emitted; see report above)". The
// METHOD-REFERENCE spelling of the same defect — `names.Where(string.Length)`,
// the type-qualified getter of #9811 — failed the same way.
//
// THE RULE. §27.3 *Admission at a target-typed non-call position*: "at a call
// argument the same check applies to the slot after §14.5's substitution —
// the body is typed, and its inferred return type must equal the target's
// return slot or implicitly convert to it (§5.1)". §14.5 phase 2: "the
// lambda's inferred return type then unifies against the function type's
// return position, binding type parameters still free. When the substituted
// return position contains no free type parameter, the lambda's inferred
// return type must equal it or implicitly convert to it (§5.1)". §27.1.1's
// last paragraph: "the admission of a **lambda literal** at a target-typed
// non-call position … is the one other site-typed bridge — the literal, like
// a formed reference, is typed at the site: its body's inferred return type
// converts to the target's return slot under §5.1". stdlib §5 declares the
// predicate's return slot: `public method Where(predicate: (T) -> bool):
// IEnumerable<T>;` — and §5.1 lists no conversion into `bool` ("Between
// integers and `bool`" is never implicit), so the slot admits a `bool`
// return type and nothing else.
//
// THE ROWS. The issue's own repro (the lambda spelling), a sibling operator
// of the same family (`Any` — every predicate-taking operator inherits the
// slot), the METHOD-REFERENCE spelling of the same defect, and THE BOUNDARY
// CONTROL — the issue's shape in its ADMITTED form, still filtering, with
// nothing leaking over 200 iterations. The boundary control is the check a
// conformance corpus case cannot express (an ASan/LSan leg over a loop), so
// it is a gtest row; it is RED under a plausible wrong fix — one that judges
// the callback's return slot against the ELEMENT type instead of the
// operator's declared `bool` slot, and so refuses the `bool`-returning
// predicate the formal admits — because then the program does not compile at
// all and the row's `ran` oracle fails.
//
// The ADMITTING TWINS — the callbacks the §5 formal admits (the `bool`-
// returning lambda, the `bool`-returning method reference) — are base-green
// controls, so they are NOT gtest rows: they are left for the conformance
// corpus under `<scratch>/probes/corpus-candidates/`, with the deciding
// sentences.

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
// REJECT 1/3 — `Where` (stdlib §5: `public method Where(predicate: (T) ->
// bool): IEnumerable<T>;`). THE ISSUE'S OWN REPRO, verbatim: on the base it
// compiled clean and codegen failed the IR verifier on the `ret i32` in the
// `bool` trampoline.
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_callback_return_slot_9862,
           where_int_predicate_rejected_spec_27_3) {
    auto r = runAot(R"(module M;
class C
  public static method Main(): int
    var names: Array<string> := ["ab", "cde"];
    var q := names.Where(lambda(s: string) => s.Length);
    return 0;
  end Main;
end C;
)");
    const auto* d = findDiag(r, returnSlotNeedle("predicate", "Where", "int"));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 2/3 — `Any` (stdlib §5: `public method Any(predicate: (T) -> bool):
// bool;`) — the sibling family: every predicate-taking operator inherits the
// `bool` return slot, so one row per operator family is enough to pin it.
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_callback_return_slot_9862,
           any_int_predicate_rejected_spec_27_3) {
    auto r = runAot(R"(module M;
class C
  public static method Main(): int
    var names: Array<string> := ["ab", "cde"];
    var q := names.Any(lambda(s: string) => s.Length);
    return 0;
  end Main;
end C;
)");
    const auto* d = findDiag(r, returnSlotNeedle("predicate", "Any", "int"));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 3/3 — the METHOD-REFERENCE spelling of the same defect: the
// type-qualified getter `string.Length` (#9811) FORMS the type
// `(string) -> int`, and §27.1.1's return bullet judges a formed value's
// return slot as a value's slot — so the `int` return type is refused at the
// `bool` slot too.
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_callback_return_slot_9862,
           where_property_reference_return_rejected_spec_27_1_1) {
    auto r = runAot(R"(module M;
class C
  public static method Main(): int
    var names: Array<string> := ["ab", "cde"];
    var q := names.Where(string.Length);
    return 0;
  end Main;
end C;
)");
    const auto* d = findDiag(r, returnSlotNeedle("predicate", "Where", "int"));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// THE BOUNDARY CONTROL: the issue's shape in its ADMITTED form — the `Where`
// callback the formal declares — still filters, and the materialized array is
// released at every scope end (no leak over 200 iterations).
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_callback_return_slot_9862,
           admitted_where_filters_and_leaks_nothing) {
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
    using var b := a.Where(lambda(x: int) => x > 1).ToArray();
    return b[0] + b[1];
  end Step;
end Program;
)");
    // 200 iterations of ([3, 1, 2] where x > 1) -> [3, 2]; b[0] + b[1] = 5.
    didNotCrash(r, 0, "1000\n");
    assertNoLeak(r);
}
