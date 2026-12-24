// fix #11335 (§27.1.1 / §36.5, v0.376): a function value that LENDS is not
// usable at a mint-announcing return slot, and the refusal now says so.
//
// §27.1.1 *Function-type assignability* (v0.376): "Mint-announcing return
// slots are announcement-bearing (the slot's declared family is
// type-announced, K6.2; unified): a function-typed value whose return slot
// (nullability stripped) is a mint-announcing type — a `Task`-family type, or
// one of the eight §29.3/§30.7 iterable and enumerator interface heads
// (`IEnumerable<T>`, `IEnumerator<T>`, …) — is usable only where the target's
// return slot (nullability stripped) is also a type of the same family ...
// A lending value is not usable where the target's return slot is
// mint-announcing, ALTHOUGH THE TYPES CONVERT: over `g: () -> Array<int>`,
// `var f: () -> IEnumerable<int> := g;` is a compile error, since a caller of
// `f` would dispose the array that `g` lends. Declare the target at the lent
// type."
//
// §36.5 (the announcement table) and K6.3 ("Containers: calls mint, storage
// lends") are the rule's other half: a slot whose declared type is a
// mint-announcing family produces a fresh, caller-owned frame at every call.
//
// THE DEFECT. The refusal was right; the MESSAGE was not. It read "the
// initializer for `f` has a type that is not implicitly convertible to the
// target type (§5.1)" — a §5.1 convertibility failure the types do NOT have
// (`Array<int>` converts to `IEnumerable<int>`), naming neither the rule nor
// the reason, and pointing the reader at the wrong rule. The conformance
// cases `s27_1_1_0371` (the function value) and `s27_6_0371` (the method
// reference) name `IEnumerable` in the message and did not carry it.
//
// The first two rows below are red on the base; the third is the BOUNDARY the
// fix must not cross (a slot that does not announce a new object), which is
// green on the base and red under the wrong fix the row names.
//
// Round 2 (the review's finding A): the message said the source LENDS its
// result, but §36.5's announcement table keys the classification on the
// DECLARED RETURN KIND, and row 1 is "`owned T` over a non-mint-announcing
// type → Owned" at every callee kind — an `owned` return is an OWNED
// transfer, not a lend. The last two rows below are red on the round-1 tip:
// they refuse an `owned`-returning source without describing it as a lend —
// at the formation site and at the function-value site.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) out += d.message + '\n';
    return out;
}

// Refused at compile time, with a diagnostic that carries every needle.
void expectRefused(const JitResult& r, const std::vector<const char*>& needles) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    bool found = false;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error) {
            bool all = true;
            for (const char* n : needles)
                if (d.message.find(n) == std::string::npos) all = false;
            if (all) found = true;
        }
    if (!found) std::cout << diagnosticText(r);
    BEZEL_EXPECT_TRUE(found);
}

// A program that IS refused, with a diagnostic that carries every needle —
// and with EXACTLY ONE error, so a fix that adds a second message (or drops
// the refusal) is caught.
void expectOneError(const JitResult& r,
                    const std::vector<const char*>& needles) {
    expectRefused(r, needles);
    if (r.diagnostics.errorCount() != 1) std::cout << diagnosticText(r);
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), static_cast<std::size_t>(1));
}

// The §27.1.1 example, verbatim: a function value over a lent `Array<int>`.
const char* const kLendingValue =
    "module Conf;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    using var xs := new Array<int>();\n"
    "    var g: () -> Array<int> := lambda() => xs;\n"
    "    var f: () -> IEnumerable<int> := g;\n"
    "    using var it := f();\n"
    "  end Main;\n"
    "end Program;\n";

// The same rule at the METHOD-REFERENCE site (§27.6): "a method or property
// reference whose result is a borrow, at any callee kind, is not formed
// against a target slot whose return is mint-announcing".
const char* const kLendingReference =
    "module Conf;\n"
    "public class Program\n"
    "  public static method Pass(q: Array<int>): Array<int> => q;\n"
    "  public static method Main()\n"
    "    var f: (Array<int>) -> IEnumerable<int> := Program.Pass;\n"
    "    using var xs := new Array<int>();\n"
    "    using var it := f(xs);\n"
    "  end Main;\n"
    "end Program;\n";

// An `owned`-returning source: §36.5's announcement table keys the
// classification on the DECLARED RETURN KIND, and row 1 is "`owned T` over a
// non-mint-announcing type → Owned" at every callee kind — so the result is
// an OWNED TRANSFER, not a lend. Nothing is lent, and no storage is
// disposed by a caller, so §27.1.1's mint/lend boundary (which governs a
// LENDING value) and §27.6's formation rule (which governs a BORROW result)
// do not describe it: the refusal keeps the house §5.1 wording.
const char* const kOwnedReturn =
    "module Conf;\n"
    "public class Program\n"
    "  public static method Make(): owned Array<int> => new Array<int>();\n"
    "  public static method Main()\n"
    "    var f: () -> IEnumerable<int> := Program.Make;\n"
    "    using var it := f();\n"
    "  end Main;\n"
    "end Program;\n";

// The same rule at the FUNCTION-VALUE site: a function value whose declared
// return kind is `owned` is an owned transfer too, so the refusal there
// describes an owned transfer and not a lend either.
const char* const kOwnedReturnValue =
    "module Conf;\n"
    "public class Program\n"
    "  public static method Make(): owned Array<int> => new Array<int>();\n"
    "  public static method Main()\n"
    "    var g: () -> owned Array<int> := Program.Make;\n"
    "    var f: () -> IEnumerable<int> := g;\n"
    "  end Main;\n"
    "end Program;\n";

// The refusal must NOT describe the source as a lend.
void expectNoLendWording(const JitResult& r) {
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.message.find("lends its result") == std::string::npos) continue;
        std::cout << diagnosticText(r);
        BEZEL_EXPECT_TRUE(false);
    }
}

}  // namespace

// The value's return slot LENDS and the target's ANNOUNCES a new object: the
// refusal names the rule, the two sides of it, and the remedy.
BEZEL_TEST(diagnostic_mint_lend_11335,
           a_function_value_that_lends_is_refused_at_a_mint_announcing_slot_spec_27_1_1) {
    expectOneError(runAot(kLendingValue),
                   {"IEnumerable<int>", "announces a new object",
                    "the function value lends its result", "27.1.1"});
}

// The same rule at the §27.6 formation site: the reference is not FORMED
// against a mint-announcing target slot.
BEZEL_TEST(diagnostic_mint_lend_11335,
           a_method_reference_that_lends_is_not_formed_at_a_mint_announcing_slot_spec_27_6) {
    expectRefused(runAot(kLendingReference),
                  {"IEnumerable<int>", "announces a new object",
                   "cannot be formed at the target type", "27.6"});
}

// THE BOUNDARY THE FIX MUST NOT CROSS. A lending value at a slot that does
// NOT announce a new object is refused for the ordinary convertibility
// reason, and the refusal keeps its own §5.1 wording — the mint/lend
// boundary is not the rule there, and §27.1.1's boundary does not reach it.
// (`Array<int>` does not reach `IEnumerator<int>` — §12.9's conformance: a
// collection implements `IEnumerable`, not `IEnumerator` — so §5.1 is the
// rule that refuses this pair.)
// RED under a plausible wrong fix: one that reports the mint/lend reason for
// EVERY function-slot refusal (here it would name §27.1.1 where §5.1 is
// the rule that refuses).
BEZEL_TEST(diagnostic_mint_lend_11335,
           a_lending_value_at_a_plain_slot_keeps_the_convertibility_refusal_spec_5_1) {
    expectRefused(
        runAot("module Conf;\n"
               "public class Program\n"
               "  public static method Main()\n"
               "    using var xs := new Array<int>();\n"
               "    var g: () -> Array<int> := lambda() => xs;\n"
               "    var f: () -> IEnumerator<int> := g;\n"
               "    using var it := f();\n"
               "  end Main;\n"
               "end Program;\n"),
        {"is not implicitly convertible to the target type", "5.1"});
}

// An `owned`-returning source is NOT a lend: §36.5's row 1 makes an
// `owned T` an OWNED transfer at every callee kind, so the mint/lend
// boundary — which governs a LENDING value — does not describe it, and the
// refusal keeps the house §5.1 wording.
//
// The base refused this pair with the house §5.1 sentence too. It is RED on
// the round-1 tip, which described the owned result as a lend ("the callee
// `Make` lends its result (`Array<int>`)" — a false sentence, and one the
// backend's own authority contradicts: "a call through a FUNCTION VALUE is
// fresh iff the callee's function type declares an `owned` return slot",
// src/codegen/LlvmBackend_Calls2.cpp).
BEZEL_TEST(diagnostic_mint_lend_11335,
           an_owned_returning_source_is_not_described_as_a_lend_spec_36_5) {
    auto r = runAot(kOwnedReturn);
    expectRefused(r,
                  {"is not implicitly convertible to the target type", "5.1"});
    expectNoLendWording(r);
}

// The SAME rule at the FUNCTION-VALUE site (§27.1.1), where the round-1 tip
// said "the function value lends its result (`Array<int>`)": a function value
// whose declared return kind is `owned` hands the result over as well.
//
// RED on the round-1 tip, which called the owned result a lend.
BEZEL_TEST(diagnostic_mint_lend_11335,
           an_owned_returning_function_value_is_not_described_as_a_lend_spec_36_5) {
    auto r = runAot(kOwnedReturnValue);
    expectRefused(r,
                  {"is not implicitly convertible to the target type", "5.1"});
    expectNoLendWording(r);
}
