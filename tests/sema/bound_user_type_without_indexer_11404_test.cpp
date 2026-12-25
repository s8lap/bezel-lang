// fix #11404 (§23.4 / §3.6 rule 2 / §14.1, v0.377) — an index on a type
// PARAMETER bound at the instantiation to a USER type that declares no
// indexer compiled, ran, exited 0, and printed the WRONG answer (a silent
// zero).
//
// THE RULE. §23.4: "An indexer is a property whose name is replaced by
// `[parameters]`" — an index expression names a DECLARED indexer, so a type
// that declares none cannot be indexed. §3.6 rule 2 and §14.1 decide a
// derived property at each instantiation, AFTER substituting the type
// arguments, so the question "does this type declare an indexer?" is asked of
// the BOUND, never of the type parameter's own spelling.
//
// THE DEFECT. The front end refuses the CONCRETE spelling — `s[0]` where
// `s: Stack` is "type `Stack` does not declare an indexer — `a[i]` requires an
// indexer (§23.4)" (`src/sema/ExprTypecheck_Exprs.cpp`'s #2800 arm) — but the
// BOUND spelling reached the compiler with the receiver's static type being
// the type PARAMETER, whose own spelling says nothing about an indexer, so
// that refusal never fired. The code generator's #7114 arm asked the question
// of the BOUND, but only for the BUILT-IN collections (`Stack<T>`, `Set<T>`,
// …): a USER type bound returned early ("a USER type: the front end owns its
// surface"), and the front end's question was never asked at the bound.
//
// MEASURED on this lane's base (`73022ecbf`, spec v0.377), `build/bezelc`
// rebuilt at that tip:
//
//   public static method F<T>(x: T): int
//     var v: int := x[0];
//     return v;
//   end F;
//   // F<Stack>(s)  (s: a user class with no indexer)
//   //   -> COMPILED, RAN, exit 0, printed 0 — with the internal notice
//   //      "lowerLocalDecl's initializer expression failed to lower to a
//   //      value for this local's slot (degraded to a zero-initialized
//   //      value) — #2434";
//
// — a SILENT wrong answer where the concrete spelling of the very same index
// is refused.
//
// THE FIX. The question is asked of the BOUND's DECLARED SURFACE — the type,
// its BASE class and its listed interfaces (§11.2) — through the ONE
// implementation, `sema::typeSymbolDeclaresIndexer` (`src/sema/Symbol.hpp`),
// which the front end's own §23.4 gate uses, so the two spellings of one
// question cannot disagree. The refusal carries the CONCRETE spelling's own
// text, byte for byte.
//
// TEST MATRIX:
//
//   T1  the issue's EXACT repro — a bound over a USER type with no indexer —
//       is REJECTED with the concrete spelling's own §23.4 diagnostic, and
//       NOT with the #2434 degraded-lowering notice that was the pre-fix
//       symptom.
//
//   T2  the same bound in the positions #7114 round 2 found — the RECEIVER of
//       a member access (`x[0].V`) — is refused too.
//
//   T3  BOUNDARY CONTROLS (at most two):
//
//       (a) a USER type that DOES declare an indexer is still admitted and
//           still READS at the bound — a gate that refused every user bound
//           would break it;
//       (b) a bound over stdlib §4.4's `Array<T>` — the built-in family's
//           legal twin — is still admitted and still READS.
//
//   The remaining shapes (a bound over a type that INHERITS its indexer from
//   a base class, a bound over an interface that declares one, a generic
//   member that is never instantiated, the CONCRETE spelling of the same
//   read) are the conformance corpus's rows — see the lane's
//   `probes/11404/corpus-candidates/` directory.

#include <string>
#include <string_view>

#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains
#include "support/aot_support.hpp"         // runAot / runAotChecked / runAotOut
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::runAotOut;

namespace {

constexpr std::string_view kSec234 = "\xC2\xA7" "23.4";

// The program: a user class with NO indexer, a generic method that indexes
// its type-parameter argument, and a call at the instantiation.
std::string progBoundNoIndexer(std::string_view read) {
    return std::string(
               "module M;\n"
               "public class Stack\n"
               "  private _v: int;\n"
               "  public constructor(v: int) _v := v; end constructor;\n"
               "  public property V: int => _v; end Stack;\n"
               "public class Program\n"
               "  public static method Main(): int\n"
               "    using var s := new Stack(40);\n"
               "    Console.WriteLine(F<Stack>(s));\n"
               "    return 0;\n"
               "  end Main;\n"
               "  public static method F<T>(x: T): int\n"
               "    var v: int := ") +
           std::string(read) +
           ";\n"
           "    return v;\n"
           "  end F;\n"
           "end Program;\n";
}

// A driver-level rejection row: the whole `bezelc` pipeline must refuse the
// program, name the concrete spelling's §23.4 diagnostic, and must NOT carry
// the #2434 degraded-lowering notice that was the pre-fix symptom.
void expectBoundRefused(const std::string& source) {
    auto r = runAot(source);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "does not declare an indexer"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, std::string(kSec234).c_str()));
    // NOT the pre-fix symptom: the #2434 internal degraded-lowering notice.
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "#2434"));
    BEZEL_EXPECT_FALSE(
        diagnosticMessageContains(r, "degraded to a zero-initialized value"));
    // NOT a crash, NOT a codegen failure, NOT a signal or a timeout.
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "terminated by signal"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "Assertion"));
}

}  // namespace

// ===========================================================================
// T1 — the issue's exact repro: a bound over a USER type with no indexer.
// Pre-fix: COMPILED, RAN, exit 0, printed 0 (the #2434 degradation).
// ===========================================================================
BEZEL_TEST(sema_bound_user_type_without_indexer_11404,
           t1_bound_over_a_user_type_without_an_indexer_rejected_spec_23_4) {
    expectBoundRefused(progBoundNoIndexer("x[0]"));
}

// ===========================================================================
// T2 — the same bound in a RECEIVER position (#7114 round 2's position).
// Pre-fix: COMPILED, RAN, exit 0, printed 0.
// ===========================================================================
BEZEL_TEST(sema_bound_user_type_without_indexer_11404,
           t2_bound_over_a_user_type_without_an_indexer_in_a_receiver_rejected_spec_23_4) {
    expectBoundRefused(progBoundNoIndexer("x[0].V"));
}

// ===========================================================================
// T3 — BOUNDARY CONTROLS (two).
// ===========================================================================
BEZEL_TEST(sema_bound_user_type_without_indexer_11404,
           t3_control_user_type_with_an_indexer_still_reads_spec_23_4) {
    // A gate that refused EVERY user bound would break this: the type
    // declares an indexer, so §23.4 admits the read. The checked oracle
    // (the ASan/LSan net) is used here: the row READS at the bound, so the
    // new arm must not disturb the disposal of what it reads.
    auto r = runAotChecked(
        "module M;\n"
        "public class Grid\n"
        "  private _v: int;\n"
        "  public constructor(v: int) _v := v; end constructor;\n"
        "  public property [i: int]: int => _v + i; end Grid;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var g := new Grid(5);\n"
        "    Console.WriteLine(F<Grid>(g));\n"
        "    return 0;\n"
        "  end Main;\n"
        "  public static method F<T>(x: T): int\n"
        "    var v: int := x[0];\n"
        "    return v;\n"
        "  end F;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "5\n");
}

BEZEL_TEST(sema_bound_user_type_without_indexer_11404,
           t3_control_bound_over_stdlib_array_still_reads_spec_23_4) {
    // stdlib §4.4's `Array<T>` declares an indexer, so the bound spelling of
    // the read is admitted — the built-in family's legal twin.
    BEZEL_EXPECT_EQ(
        runAotOut(
            "module M;\n"
            "public class Program\n"
            "  public static method Main(): int\n"
            "    var a: Array<int> := [1, 2, 3];\n"
            "    Console.WriteLine(F<Array<int>>(a));\n"
            "    return 0;\n"
            "  end Main;\n"
            "  public static method F<T>(x: T): int\n"
            "    var v: int := x[0];\n"
            "    return v;\n"
            "  end F;\n"
            "end Program;\n"),
        std::string("1"));
}
