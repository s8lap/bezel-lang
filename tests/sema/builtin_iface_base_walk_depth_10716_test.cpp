// Regression for #10716: the §14.2 rule 1 base-class walk was depth-bounded
// at 64, so a LEGAL hierarchy deeper than 64 levels was REFUSED at the bound
// with the §14.2 constraint diagnostic even though the member IS inherited
// (§14.2 rule 1, §12.10, v0.361).
//
// THE RULE
// ========
// spec §14.2 (v0.361) *Interface conformance* (docs/Bezel_Language_Spec.md):
//
//   "1. **T is a class** that lists I (or any interface extending I) in its
//    inheritance clause, that inherits from a class which conforms to I, or
//    that conforms **implicitly** — every class conforms to `IDisposable`
//    without listing it (§28.2). **Implementation may be direct (the class
//    declares the matching members), inherited (a base class declares them),
//    or compiler-generated (the implicit `Dispose`).**"
//
// and *Type-parameter bounds*:
//
//   "`where T: IFoo` admits exactly the substitutions for which T conforms to
//    `IFoo` per the rule above."
//
// stdlib §2.18 (v0.361) declares the member the rule means:
//
//   public interface IFormattable
//     method ToString(format: string): string;
//   end IFormattable;
//
// and spec §12.10 (v0.361) *Inheritance cycles* puts NO limit on a hierarchy's
// DEPTH — it refuses a CYCLE:
//
//   "An inheritance cycle is a compile error. A type may not, directly or
//    transitively, list itself among its base types — neither as the base class
//    of a class, nor as an extended interface of an interface."
//
// THE DEFECT
// ==========
// The §14.2 rule 1 member obligation is read for a CLASS at a declaration-less
// built-in interface bound by walking the class's base-class closure
// (`candidateOrBaseDeclaresMember`, src/sema/TypeResolution_Checks.cpp). That
// walk carried a DEPTH bound:
//
//   const std::size_t kMaxWalk = 64;  // defensive: the hierarchy is acyclic
//   if (depth > kMaxWalk) return false;
//
// Past the bound the walk returned FALSE — it REPORTED THE OBLIGATION AS
// UNMET — so a legal hierarchy deeper than 64 levels was refused at the bound
// with the §14.2 constraint diagnostic. The diagnostic named the CONSTRAINT,
// not the cutoff, so a reader had no way to tell a genuinely non-conforming
// candidate from a legal deep one.
//
// MEASURED on the base (the staging tip r30-c1 = 0e6959780, which carries the
// #10659 fix that introduced the walk), with the issue's own repro — one chain
// of `n` classes with `ToString(format: string): string` declared at the
// BOTTOM and `C{n}` at the top, used as `Repo<C{n}>` at `where T:
// IFormattable`:
//
//   n =  2, 10, 63, 64  ->  ADMITTED   (no diagnostic, exit 0)
//   n = 65, 66, 70      ->  REFUSED    ("type argument `C{n}` does not satisfy
//                                          the constraint
//                                          `where T: IFormattable` (§14.2)")
//
// The cutoff is EXACTLY 65 and the identical program differs between n = 64
// and n = 65, so the cutoff is the only cause.
//
// THE FIX
// =======
// The depth bound is REMOVED and replaced by a VISITED set over the
// base-class closure — the cycle guard the bound's own comment claimed ("the
// hierarchy is acyclic") but did not implement. The walk now reaches a class
// at ANY depth, so the inherited member discharges the obligation exactly as
// §14.2 rule 1's "inherited (a base class declares them)" says it does.
//
// THE TERMINATION ARGUMENT (repeated here so a reader can check it without
// leaving this file): the walk READS the base-type graph and never CREATES a
// symbol, so the graph it traverses is FIXED and FINITE; the visited set
// admits each reachable declaration ONCE; the worklist can only lose entries —
// so the walk runs at most (number of reachable declarations) iterations. A
// CYCLIC chain is cut by the visited set at the second visit of the class
// that closes the cycle, so it terminates too: §12.10 refuses a cycle, but
// that refusal and this reading of the bound are INDEPENDENT checks and the
// walk may not rely on their order.
//
// THE ROWS
// ========
// Two rows, each RED on the base and GREEN with the fix:
//
//   * deep_legal_hierarchy_inheriting_the_member_is_admitted_14_2 — the
//     issue's own repro: the legal deep hierarchy is ADMITTED and the program
//     RUNS. On the base it is refused, so the row is red there.
//
//   * deep_legal_and_non_conforming_instantiations_name_only_the_non_conforming_one_14_2
//     — the ANTI-INVERSION row. One program carries BOTH a conforming deep
//     instantiation and a NON-CONFORMING deep one; the row asserts that the
//     refusal names the NON-CONFORMING type argument, at a real source
//     location, with the §14.2 text, and that it does NOT name the conforming
//     one. On the base the false rejection adds a second diagnostic naming the
//     conforming argument, so the row is red there; with the fix the refusal
//     is unchanged in kind — the obligation is NOT widened, only the false
//     rejection is gone.
//
// and one BOUNDARY CONTROL — the shape a corpus case cannot express, because
// it asserts the ABSENCE OF A HANG:
//
//   * cyclic_base_chain_is_reported_as_circular_inheritance_12_10 — a cyclic
//     base chain reaches the §14.2 walk, and the compiler must report
//     §12.10's "circular inheritance detected" rather than recursing without
//     bound. It is GREEN on both arms by design, and RED under a wrong fix
//     that walks the cycle without a guard (named in the commit body).
//
// The other admitting shapes (a class that DECLARES the member, a class that
// INHERITS it at a SHALLOW depth, a nullable type argument) are GREEN on the
// base too, so they are NOT gtest rows (lane contract §7): they are harvested
// into the conformance corpus from this lane's probe directory
// (`corpus-candidates/`).

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// True iff some ERROR-severity diagnostic contains `needle`.
bool hasErrorContaining(const JitResult& r, const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            return true;
    return false;
}

// The concatenated text of every diagnostic — the ASan / LSan report reaches
// the harness inside a diagnostic message.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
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

// The §14.2 constraint diagnostic, verbatim (src/sema/TypeResolution_Checks.cpp,
// the bound-adherence refusal).
std::string constraintDiagnostic(const std::string& argName) {
    return "type argument `" + argName +
           "` does not satisfy the constraint `where T: IFormattable` (§14.2)";
}

// A chain of `depth` classes `B0 … B{depth-1}` in which `B0` LISTS
// `IFormattable` and DECLARES `ToString(format: string): string`, each
// `Bi` extending `B{i-1}`, topped by `C{depth}: B{depth-1}`.
//
// The member is declared at the BOTTOM on purpose: the whole point is that a
// class INHERITS it through the whole chain, which is §14.2 rule 1's
// "inherited (a base class declares them)".
//
// The chain does NOT open the module — the caller does, once.
std::string conformingChain(int depth) {
    std::string r = "public class B0: IFormattable ";
    r += "public method ToString(format: string): string => \"x\"; end B0; ";
    for (int i = 1; i < depth; ++i) {
        const std::string prev = "B" + std::to_string(i - 1);
        r += "public class B" + std::to_string(i) + ": " + prev +
             " end B" + std::to_string(i) + "; ";
    }
    r += "public class C" + std::to_string(depth) + ": B" +
         std::to_string(depth - 1) + " end C" + std::to_string(depth) + "; ";
    return r;
}

// The same chain with NO member anywhere: `E0 … E{depth-1}` and
// `D{depth}: E{depth-1}`, none of them listing `IFormattable` and none
// declaring `ToString`. A candidate for `where T: IFormattable` that conforms
// to NOTHING owes the member, so it must still be REFUSED.
std::string nonConformingChain(int depth) {
    std::string r = "public class E0 end E0; ";
    for (int i = 1; i < depth; ++i) {
        const std::string prev = "E" + std::to_string(i - 1);
        r += "public class E" + std::to_string(i) + ": " + prev +
             " end E" + std::to_string(i) + "; ";
    }
    r += "public class D" + std::to_string(depth) + ": E" +
         std::to_string(depth - 1) + " end D" + std::to_string(depth) + "; ";
    return r;
}

// The generic that carries the bound, and the class that uses it.
std::string repoAndUse(const std::string& argName) {
    std::string r = "public class Repo<T> where T: IFormattable end Repo; ";
    r += "public class Use private _r: Repo<" + argName + ">?; end Use; ";
    return r;
}

// The program's entry point — it prints one line, so "the program ran" is an
// observation and not a tautology.
std::string mainProgram(int rounds) {
    std::string r = "public class Program public static method Main() ";
    r += "var i: int := 0; ";
    r += "while i < " + std::to_string(rounds) + " do ";
    r += "using var u: Use := new Use(); ";
    r += "Console.WriteLine(\"ok\"); ";
    r += "i := i + 1; ";
    r += "end while; ";
    r += "end Main; end Program; ";
    return r;
}

}  // namespace

// ============================================================================
// THE ISSUE'S OWN REPRO — a legal hierarchy 70 levels deep whose member is
// INHERITED from the bottom of the chain.
//
// On the base the program is REFUSED at the bound ("type argument `C70` does
// not satisfy the constraint `where T: IFormattable` (§14.2)"); with the fix
// it is ADMITTED and RUNS.
// ============================================================================

// per §14.2 rule 1 and §12.10, fix #10716
BEZEL_TEST(builtin_iface_base_walk_depth_10716,
           deep_legal_hierarchy_inheriting_the_member_is_admitted_14_2) {
    auto r = runAot("module M; " + conformingChain(70) + repoAndUse("C70") +
                    mainProgram(20));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    std::string expected;
    for (int i = 0; i < 20; ++i) expected += "ok\n";
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    assertNoLeak(r);
}

// ============================================================================
// THE ANTI-INVERSION ROW — the fix removes the FALSE rejection and NOTHING
// else. One program carries BOTH a conforming deep instantiation (`Repo<C70>`)
// and a NON-CONFORMING deep one (`Repo<D70>`, whose chain declares no member
// anywhere).
//
// The refusal must name the NON-CONFORMING type argument, at a real source
// location, with the §14.2 text — and it must NOT name the conforming one.
//
// On the base the walk stopped at 64 levels, so BOTH arguments were reported
// ("type argument `C70` …" and "type argument `D70` …"): the row is red
// there. With the fix only `D70` is reported.
// ============================================================================

// per §14.2 rule 1 and §12.10, fix #10716
BEZEL_TEST(builtin_iface_base_walk_depth_10716,
           deep_legal_and_non_conforming_instantiations_name_only_the_non_conforming_one_14_2) {
    auto r = runAot("module M; " + conformingChain(70) + nonConformingChain(70) +
                    repoAndUse("C70") +
                    "public class Use2 private _r: Repo<D70>?; end Use2; " +
                    mainProgram(1));
    // The refusal is a compile-time refusal at a REAL source location — not a
    // crash, not a timeout, not a runtime failure.
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    // The §14.2 constraint diagnostic names the NON-CONFORMING type argument.
    BEZEL_EXPECT_TRUE(
        hasErrorContaining(r, constraintDiagnostic("D70")));
    // … and NOT the conforming one. This is the assertion the fix turns from
    // red to green: on the base the walk stopped at 64 levels, so the
    // conforming argument was reported too.
    BEZEL_EXPECT_FALSE(hasErrorContaining(r, "type argument `C70`"));
    // … and exactly ONE constraint refusal is reported — the true one.
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, "does not satisfy the constraint"),
                     1);
    assertNoLeak(r);
}

// ============================================================================
// THE SUITE'S BOUNDARY CONTROL — the shape a corpus case cannot express,
// because it asserts the ABSENCE OF A HANG.
//
// A CYCLIC base chain reaches the §14.2 walk. §12.10 requires the cycle to be
// REPORTED ("An inheritance cycle is a compile error"), and the walk that
// replaced the depth bound must terminate on it rather than recurse without
// bound: the visited set cuts the chain at the second visit of the class that
// closes the cycle.
//
// GREEN on both arms by design; RED under a wrong fix that walks the cycle
// without a guard (named in the commit body). The harness's own hang timeout
// is what turns a non-terminating walk into a failure rather than a hang.
// ============================================================================

// per §12.10 and §14.2 rule 1, fix #10716
BEZEL_TEST(builtin_iface_base_walk_depth_10716,
           cyclic_base_chain_is_reported_as_circular_inheritance_12_10) {
    auto r = runAot(
        "module M; "
        "public class A: B, IFormattable end A; "
        "public class B: A end B; "
        "public class Repo<T> where T: IFormattable end Repo; "
        "public class Use private _r: Repo<A>?; end Use; "
        "public class Program public static method Main() "
        "Console.WriteLine(\"ok\"); end Main; end Program; ");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    // §12.10's own refusal arrives…
    BEZEL_EXPECT_TRUE(hasErrorContaining(r, "circular inheritance detected"));
    // … and the compiler neither crashed nor hung.
    BEZEL_EXPECT_FALSE(hasErrorContaining(r, "compiler CRASHED"));
    BEZEL_EXPECT_FALSE(hasErrorContaining(r, "terminated by signal"));
    BEZEL_EXPECT_FALSE(hasErrorContaining(r, "did not finish within"));
    BEZEL_EXPECT_FALSE(hasErrorContaining(r, "did not terminate within"));
    assertNoLeak(r);
}
