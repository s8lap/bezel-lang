// fix #10154 — a collection literal in a RECEIVER position (spec §15.4,
// v0.361).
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
//   A RECEIVER position is NEITHER of §15.4's two admitted contexts. A member
//   access's receiver carries no type annotation, and it is not a method
//   call's PARAMETER position: the member NAME is resolved against the
//   receiver's DECLARED type (§26.5), and a collection literal has none. So
//   the literal in a receiver position has no determinable target type, and
//   §15.4's "compile error" sentence governs it.
//
// THE DEFECT (MEASURED on the base of this branch, r30-c1 @ 315d0300a). The
// literal was left untyped (§15.4 is right that it has no type of its own),
// the member access on it had no receiver type to resolve against, so the
// access stayed UNTYPED, and codegen's `lowerExpr` returned null for it:
//
//   * as a CALL ARGUMENT — the issue's own repro,
//     `new PlainBox([500, 7].Count)` — codegen's `buildOrderedArgs` reported
//     the INTERNAL error "lowerExpr returned null for call argument in
//     buildOrderedArgs — #1386" TWICE, and the compile failed with no
//     user-facing diagnostic and no remedy text;
//
//   * as a STATEMENT ARGUMENT — `[1, 2].Contains(1)` — the access lowered to
//     NOTHING, and codegen's #3079 warning ("the argument of this
//     `Console.WriteLine` failed to lower to a value, so the whole statement
//     emits nothing") let the program COMPILE, RUN, and print a wrong answer.
//
// ORACLE. The oracle is the DIAGNOSTIC (a silent acceptance — or a degraded
// statement — is invisible in an exit code): each row below pins the §15.4
// refusal, its TEXT, and its LOCATION (the literal's own line and column).
// The rows also pin that the codegen INTERNAL error is gone: on the base the
// ICE answered the call-argument shape, so a row that only checked "the
// program did not run" would be green on the base for the WRONG reason.
//
// THE ADMITTING TWINS (an annotated local, then `.Count`; a literal at a
// method call's PARAMETER position) are in the lane's probe directory under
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
const char* kReceiverRefusal =
    "collection literal has no determinable target type in receiver position";

// The issue's literal repro, VERBATIM (the program text of #10154). The
// collection literal sits at LINE 9, COLUMN 27 — the same place the base's
// #1386 internal error was reported.
const char* kIssueRepro =
    "module M;\n"
    "public class PlainBox\n"
    "  protected _t: int;\n"
    "  public constructor(t: int) _t := t; end constructor;\n"
    "  public method Get(): int => _t;\n"
    "end PlainBox;\n"
    "public class C\n"
    "  public static method Main()\n"
    "    var b := new PlainBox([500, 7].Count);\n"
    "    Console.WriteLine(\"v=\" + b.Get().ToString());\n"
    "  end Main;\n"
    "end C;\n";

// A method-call receiver: the literal is the receiver of `.Contains`, and
// the call's argument is what a literal-as-argument would look like. The
// literal sits at LINE 4, COLUMN 23.
const char* kMethodCallReceiver =
    "module M;\n"
    "public class C\n"
    "  public static method Main()\n"
    "    Console.WriteLine([1, 2].Contains(1).ToString());\n"
    "  end Main;\n"
    "end C;\n";

// The `?.` spelling. §7.5 rule 2 (v0.359): "`x?.M` resolves `M` as `x.M`
// does" — the two spellings of ONE member must answer alike. The literal
// sits at LINE 4, COLUMN 23.
const char* kNullCondReceiver =
    "module M;\n"
    "public class C\n"
    "  public static method Main()\n"
    "    Console.WriteLine([1, 2]?.Count.ToString());\n"
    "  end Main;\n"
    "end C;\n";

// The refusal, at the LITERAL's own location.
bool refusedAt(const JitResult& r, const char* loc) {
    return diagnosticMessageContains(r, loc) &&
           diagnosticMessageContains(r, kReceiverRefusal) &&
           diagnosticMessageContains(r, "cannot infer target type") &&
           diagnosticMessageContains(r, "(§15.4)");
}

}  // namespace

// ROW 1 — the issue's literal repro, VERBATIM. The receiver is the literal
// `[500, 7]` of a `.Count` member access, used as a call argument. On the
// base this reached codegen and aborted the compile with the #1386 internal
// error; it is now refused in sema with §15.4's diagnostic, at the literal.
BEZEL_TEST(sema_collection_literal_receiver_10154,
           member_receiver_literal_is_rejected_spec_15_4) {
    JitResult r = runAot(kIssueRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(refusedAt(
        r, ":9:27: collection literal has no determinable target type in "
           "receiver position"));
    // The codegen internal error this replaces must not answer any more.
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "internal:"));
}

// ROW 2 — a METHOD-CALL receiver: the literal is the receiver of
// `.Contains`, and the member is a METHOD, so the member name is resolved
// against the receiver's declared type — which a collection literal does not
// have. On the base this compiled with only codegen's #3079 degradation
// warning and the program ran with a wrong answer; it is now refused.
BEZEL_TEST(sema_collection_literal_receiver_10154,
           method_call_receiver_literal_is_rejected_spec_15_4) {
    JitResult r = runAot(kMethodCallReceiver);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(refusedAt(
        r, ":4:23: collection literal has no determinable target type in "
           "receiver position"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "internal:"));
}

// ROW 3 — the `?.` spelling of the same member. §7.5 rule 2: "`x?.M`
// resolves `M` as `x.M` does", so the two spellings of ONE member must answer
// alike; refusing only the `.` spelling would leave this one degrading to
// nothing behind a warning.
BEZEL_TEST(sema_collection_literal_receiver_10154,
           nullcond_receiver_literal_is_rejected_spec_15_4) {
    JitResult r = runAot(kNullCondReceiver);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(refusedAt(
        r, ":4:23: collection literal has no determinable target type in "
           "receiver position"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "internal:"));
}
