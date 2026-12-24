// fix #11370 (§14.2, v0.376): the compiler SEGFAULTED while resolving a
// type bound that names the very generic that declares it —
// `class A<T> where T: IA<A<A<T>>>`.
//
// THE CAUSE. §14.2 reads a type bound "at the instantiation, under the
// arguments that instantiation supplies", so resolving a bound expands its
// type arguments. A bound that NAMES ITS OWN generic makes that expansion
// re-enter the same work: resolving `IA<A<A<T>>>` resolves the type
// argument `A<A<T>>`, and resolving THAT instantiation runs the constraint
// check for A's own parameter again, which resolves the bound again. The
// bound's shape does not GROW — it is a fixed point — so the recursion
// never ended and the compiler died with SIGSEGV while resolving the
// DECLARATION. The program formed no instantiation at all, so nothing
// about the program was ever wrong: the crash was in the compiler's own
// well-formedness walk.
//
// THE FIX. A re-entrancy guard on resolving a constraint's bound AST,
// keyed PER BOUND (the bound's own AST node) — the sibling of the
// existing `inOpenParamTypeBound_` guard (#9209) on the other reader of
// the same bound. A re-entrant resolution of the SAME bound answers
// "not decidable here" (no diagnostic), exactly as the open-parameter
// reader's own guard answers; the OUTER resolution completes normally, so
// the bound is read in full at the first site that asks for it.
//
// It is a CYCLE guard, not a depth limit: it fires only when the SAME
// bound is being resolved higher up the stack, so a program that nests a
// bound deeply but FINITELY (`A<A<A<int>>>`) is still resolved in full.
//
// WHAT THE PROGRAM SEES NOW. The declaration is refused with a real
// §14.2 diagnostic (the bound's own type argument `A<T>` does not satisfy
// `where T: IA<A<A<T>>>`), and §14.6's bounded-closure rule fires its own
// "growing argument" diagnostic at the declaration — the rule that could
// never run before, because the compiler died first.
//
// These rows are the ISSUE's own repros. Each is RED on the base (the
// compiler CRASHES — the AOT harness reports "compiler CRASHED (signal
// 11)") and GREEN with the fix (a clean refusal with a real location).
//
// The admitting twin — `class A<T> where T: IA<A<T>>` (ONE level), which
// compiles clean on the base — is NOT a gtest row: it is green on both
// arms, so it pins nothing. It is filed as a corpus candidate with its
// spec sentence under the lane's probe directory (`corpus-candidates/`,
// lane contract §7).

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation, diagnosticMessageContains
#include "support/aot_support.hpp"         // runAot
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// The interface the bound names — a generic interface, so the bound's own
// type argument is a constructed type.
const char* kIA =
    "public interface IA<T> "
    "  method G(x: T): int; "
    "end IA; ";

// Asserts that the compiler ANSWERED the program — it did not crash, and
// it refused the declaration with a real-location §14.2 diagnostic.
//
// The "did not crash" assertion is what makes the row red on the base:
// the AOT harness forks the compile, so the base's SIGSEGV surfaces as
// `ran == false` with a "compiler CRASHED (signal 11)" diagnostic and NO
// real-location diagnostic at all.
void expectSelfBoundAnswered(const std::string& program) {
    auto r = runAot(program);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "terminated by signal"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(r, "does not satisfy the constraint"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "\xC2\xA7" "14.2"));
}

}  // namespace

// =====================================================================
// fix #11370 / §14.2 — the issue's own repro
// =====================================================================

// `class A<T> where T: IA<A<A<T>>>` — the reported shape. On the base the
// compiler dies with SIGSEGV while resolving the DECLARATION.
BEZEL_TEST(self_referential_type_bound_11370,
           self_referential_bound_is_answered_not_crashed_spec_14_2) {
    expectSelfBoundAnswered(
        std::string("module M; ") + kIA +
        "public class A<T> where T: IA<A<A<T>>> "
        "end A; "
        "class Program "
        "  public static method Main(): int "
        "    return 0; "
        "  end Main; "
        "end Program;");
}

// =====================================================================
// fix #11370 / §14.2 — the class-bound shape WITH an instantiation
// =====================================================================

// The issue's neighbour table: `class A<T> where T: A<A<T>>` plus
// `class C: A<int> end C;` — the bound names the declaring class, and the
// program DOES form an instantiation. On the base this crashes too, and
// with the fix the instantiation is refused at its own site: "type
// argument `int` does not satisfy the constraint `where T: A<A<T>>`".
BEZEL_TEST(self_referential_type_bound_11370,
           self_referential_class_bound_at_instantiation_spec_14_2) {
    expectSelfBoundAnswered(
        std::string("module M; ") + kIA +
        "public class A<T> where T: A<A<T>> "
        "end A; "
        "public class C: A<int> "
        "end C; "
        "class Program "
        "  public static method Main(): int "
        "    return 0; "
        "  end Main; "
        "end Program;");
}
