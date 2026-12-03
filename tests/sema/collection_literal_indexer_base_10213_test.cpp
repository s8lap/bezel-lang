// fix #10213 — a collection literal in an INDEX expression's BASE position
// (spec §15.4, v0.361).
//
// WHAT THE SPEC REQUIRES.
//
//   spec §15.4 (v0.361): "A collection literal has no standalone type. It is
//   well-typed only in a context that provides the target type: a **type
//   annotation**, or the parameter type of a method call." And: "A collection
//   literal in a position where no target type is determinable is a compile
//   error" — the spec's own example names the error `cannot infer target
//   type` (`var x := [1, 2, 3]; // ERROR: cannot infer target type`).
//
//   An INDEXER's BASE is NEITHER of §15.4's two admitted contexts. The base
//   carries no type annotation, and it is not a method call's PARAMETER
//   position: the INDEXER is resolved against the base's DECLARED type
//   (§23.4), and a collection literal has none. So the literal in a base
//   position has no determinable target type, and §15.4's "compile error"
//   sentence governs it.
//
// THE DEFECT (MEASURED on the base of this branch, r30-c1 @ fed208fe3). The
// literal was left untyped (§15.4 is right that it has no type of its own),
// the index expression had no base type to resolve its indexer against, so
// the access stayed UNTYPED, and codegen's `lowerExpr` returned null for it:
//
//   * as an ASSIGNMENT's right-hand side — `t := t + [1, 2][0];` — codegen
//     reported the INTERNAL warning "assignment RHS expression failed to
//     lower to a value for this assignment's target (store dropped — target
//     retains its previous value) — #2961", the compile SUCCEEDED, and the
//     program RAN and printed `0` — the store was silently dropped, so the
//     program's answer was WRONG;
//
//   * as a STATEMENT's argument — `Console.WriteLine([1, 2][0].ToString());`
//     — codegen reported the INTERNAL warning "the argument of this
//     `Console.WriteLine` failed to lower to a value, so the whole statement
//     emits nothing — not even the line terminator (stdlib §2.1 / §21.9) —
//     #3079", the compile SUCCEEDED, and the program RAN printing NOTHING.
//
// Neither shape is a compile error, so the defect is invisible in an exit
// code: it is a silent miscompile behind an `internal:` warning.
//
// ORACLE. The oracle is the DIAGNOSTIC (a silent acceptance — or a degraded
// statement — is invisible in an exit code): each row below pins the §15.4
// refusal, its TEXT, and its LOCATION (the literal's own line and column).
// The rows also pin that the codegen INTERNAL warning is gone: on the base
// the compile SUCCEEDED and the warning was the only sign of the defect, so a
// row that only checked "the program did not run" would be green on the base
// for the WRONG reason.
//
// WHY THERE IS NO LEAK LOOP AND NO STDOUT ASSERTION HERE. The neighbouring
// #10154 rows (tests/sema/collection_literal_receiver_10154_test.cpp) pin
// the same §15.4 refusal in the RECEIVER position with exactly this shape,
// and this row's subject is a COMPILE-TIME refusal: the program never runs,
// so there is no allocation to leak (a 200x leak loop would measure nothing
// — the process is never started), no stdout and no exit code. Asserting
// them here would be the vacuous-oracle trap CLAUDE.md warns about.
//
// THE ADMITTING TWINS (a literal under a type annotation; a literal at a
// method call's parameter position; a literal as an indexer's INDEX argument
// at a typed collection) are in the lane's probe directory under
// `corpus-candidates/` — they are green on the base, so they belong to the
// conformance corpus, not to a gtest row.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// The §15.4 refusal, with the spec's own name for the error and the
// §-citation.
const char* kIndexerBaseRefusal =
    "collection literal has no determinable target type in indexer base "
    "position";

// The issue's literal repro, VERBATIM (the program text of #10213). The
// collection literal sits at LINE 5, COLUMN 14 — the position the base's
// #2961 dropped-store warning pointed near (5:10 is the assignment's own
// `+`).
const char* kIssueRepro =
    "module M;\n"
    "public class C\n"
    "  public static method Main()\n"
    "    var t := 0;\n"
    "    t := t + [1, 2][0];\n"
    "    Console.WriteLine(t.ToString());\n"
    "  end Main;\n"
    "end C;\n";

// The STATEMENT-position twin: the literal is the base of the index
// expression whose result is the argument of a `Console.WriteLine`. The
// literal sits at LINE 4, COLUMN 23 — the position the base's #3079
// degraded-statement warning was reported at.
const char* kStatementPosition =
    "module M;\n"
    "public class C\n"
    "  public static method Main()\n"
    "    Console.WriteLine([1, 2][0].ToString());\n"
    "  end Main;\n"
    "end C;\n";

// The NESTED spelling: the base is a collection literal whose ELEMENTS are
// collection literals. The outer literal is still a base position, so it is
// refused at the outer literal's own location. The literal sits at LINE 4,
// COLUMN 23.
const char* kNestedBase =
    "module M;\n"
    "public class C\n"
    "  public static method Main()\n"
    "    Console.WriteLine([[1], [2]][0].ToString());\n"
    "  end Main;\n"
    "end C;\n";

// The refusal, at the LITERAL's own location.
bool refusedAt(const JitResult& r, const char* loc) {
    return diagnosticMessageContains(r, loc) &&
           diagnosticMessageContains(r, kIndexerBaseRefusal) &&
           diagnosticMessageContains(r, "cannot infer target type") &&
           diagnosticMessageContains(r, "(§15.4)");
}

}  // namespace

// ROW 1 — the issue's literal repro, VERBATIM. The collection literal is the
// BASE of the index expression on the right-hand side of an assignment. On
// the base this reached codegen, drew the #2961 dropped-store warning,
// compiled, and RAN with the wrong answer (`0`); it is now refused in sema
// with §15.4's diagnostic, at the literal.
BEZEL_TEST(sema_collection_literal_indexer_base_10213,
           indexer_base_literal_is_rejected_spec_15_4) {
    JitResult r = runAot(kIssueRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(refusedAt(
        r, ":5:14: collection literal has no determinable target type in "
           "indexer base position"));
    // The codegen internal warning this replaces must not answer any more.
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "internal:"));
}

// ROW 2 — the STATEMENT-position twin. The literal is the base of the index
// expression whose result is the argument of a `Console.WriteLine`. On the
// base this drew the #3079 degraded-statement warning, compiled, and RAN
// printing NOTHING; it is now refused.
BEZEL_TEST(sema_collection_literal_indexer_base_10213,
           statement_position_indexer_base_literal_is_rejected_spec_15_4) {
    JitResult r = runAot(kStatementPosition);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(refusedAt(
        r, ":4:23: collection literal has no determinable target type in "
           "indexer base position"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "internal:"));
}

// ROW 3 — the NESTED spelling: the base literal's own elements are
// collection literals. The base is still a base position (the outer literal
// is what the indexer would be resolved against), so it is refused at the
// OUTER literal's location.
BEZEL_TEST(sema_collection_literal_indexer_base_10213,
           nested_indexer_base_literal_is_rejected_spec_15_4) {
    JitResult r = runAot(kNestedBase);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(refusedAt(
        r, ":4:23: collection literal has no determinable target type in "
           "indexer base position"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "internal:"));
}
