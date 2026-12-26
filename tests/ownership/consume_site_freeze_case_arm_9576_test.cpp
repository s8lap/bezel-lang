// Regression test for issue #9576 — the §28.3.9 consume-site freeze's body-local
// use pre-scan (MethodOwnership::collectBorrowUsesStmt / recordBorrowUseExpr,
// src/ownership/Ownership_Checks.cpp) had NO arm for `case`, neither the
// statement form nor the expression form, so a read or store of a borrow holder
// that appears ONLY inside a `case` was never recorded. The consume of the
// holder's source (here the reassignment `a := new Res();`, which disposes the
// old value) was therefore admitted while the holder's value was still held by a
// collection, and the later read of that collection hit freed memory.
//
// THE DEFECT (MEASURED on the base r30-c1 @ d2a5429c0, `bezelc --sanitize=address`;
// the issue's literal repro, probe z19):
//
//   var a := new Res();
//   var lst := new Array<Res>();
//   for var j in 0..<3 do
//     var b := a;
//     case j of
//       0 => lst.Add(b),
//       _ => lst.Add(b)
//     end case;
//     a := new Res();
//   end;
//   acc := acc + lst[0].N;
//
// COMPILES on the base and the run dies with `AddressSanitizer: heap-use-after-
// free` on the read of `lst[0].N`. The identical program written with `if` / `else`
// (or a plain `lst.Add(b);`) is REJECTED on the base with "cannot consume `a`
// here: the borrow held by `b` is still live" — the `case` form must behave the
// same.
//
// THE SPEC. §28.3.9 (v0.360) *The consume-site freeze*: "A borrow is *live* at a
// consume site when some path from the site reaches a later use of it". A store
// of the borrow inside any `case` position (scrutinee, guard, arm body) is a use
// of it exactly as the same store inside an `if` is (§28.9, §28.14).
//
// THE COMPOUND FORMS THE PRE-SCAN HAD NO ARM FOR (each row below is RED on the
// base and GREEN with the fix; each was measured on the base as an accepted
// program that dies under ASan with heap-use-after-free):
//   - CaseStmt: arm body (rows 1, 2), scrutinee (3), arm guard (4);
//   - CaseExpr: arm result (5, 6), scrutinee (7), arm guard (8);
//   - RangeExpr bound (9);
//   - CollectionLiteralExpr element (10) and dictionary key (11);
//   - WithExpr assignment value (12);
//   - TryStmt catch-arm `when` guard (13).
// ALREADY COVERED on the base (measured rejected there, no change needed):
// IfStmt, WhileStmt, ForStmt iterable, DoEndBlock, the ConditionalExpr (`if`
// expression), BinaryExpr (`??` included), UnaryExpr, PostfixBang, TypeTest,
// NewExpr, ThrowExpr, interpolated holes, lambda bodies, BindExpr, try/finally
// bodies, yield (#9078).
//
// ORACLE. `runAotChecked` — the checked AOT path (compile, ASan link, native
// exec). Every row asserts the SPECIFIC §28.3.9 diagnostic, so it is RED on the
// base (the program compiles, the diagnostic is absent) and GREEN with the fix.
// The loop runs 200 iterations so the base arm's use-after-free is a repeated
// runtime defect rather than a one-shot accident.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::diagnosticMessageContains;
using bezel::test::runAotChecked;

namespace {

// The program template: `b` borrows the loop-owned `a`; BODY is the position
// under test (it stores `b` into `lst`); then `a` is reassigned, which disposes
// the old value that `lst` still holds.
std::string program(const std::string& body) {
    return std::string(
               "module P; "
               "import System; "
               "import System.Collections; "
               "public record Pt(X: int, Y: int); "
               "public class Res "
               "  public N: int := 7; "
               "  public constructor() end constructor; "
               "end Res; "
               "public class Util "
               "  public static method Keep(l: Array<Res>, r: Res): int "
               "    l.Add(r); "
               "    return 1; "
               "  end Keep; "
               "end Util; "
               "public class Program "
               "  public static method Main(): int "
               "    var a := new Res(); "
               "    var acc := 0; "
               "    var lst := new Array<Res>(); "
               "    for var j in 0..<200 do "
               "      var b := a; ") +
           body +
           " a := new Res(); "
           "    end; "
           "    acc := acc + lst[0].N; "
           "    Console.WriteLine(acc); "
           "    return 0; "
           "  end Main; "
           "end Program;";
}

void expectConsumeSiteFreeze(const JitResult& r) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "cannot consume `a` here"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "borrow held by `b`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "consume-site freeze"));
}

}  // namespace

// ROW 1 — the issue's literal repro (probe z19): the store sits in the arms of a
// statement `case`.
BEZEL_TEST(consume_site_freeze_case_arm_9576, case_stmt_arm_store_is_rejected) {
    expectConsumeSiteFreeze(runAotChecked(program(
        "case j of "
        "  0 => lst.Add(b), "
        "  _ => lst.Add(b) "
        "end case; ")));
}

// ROW 2 — the same store in `do … end` block arms.
BEZEL_TEST(consume_site_freeze_case_arm_9576,
           case_stmt_block_arm_store_is_rejected) {
    expectConsumeSiteFreeze(runAotChecked(program(
        "case j of "
        "  0 => do lst.Add(b); end, "
        "  _ => do lst.Add(b); end "
        "end case; ")));
}

// ROW 3 — the store is in the statement `case` SCRUTINEE.
BEZEL_TEST(consume_site_freeze_case_arm_9576,
           case_stmt_scrutinee_store_is_rejected) {
    expectConsumeSiteFreeze(runAotChecked(program(
        "case Util.Keep(lst, b) of "
        "  _ => do acc := acc + 1; end "
        "end case; ")));
}

// ROW 4 — the store is in an arm GUARD of a statement `case`.
BEZEL_TEST(consume_site_freeze_case_arm_9576,
           case_stmt_guard_store_is_rejected) {
    expectConsumeSiteFreeze(runAotChecked(program(
        "case j of "
        "  0 when Util.Keep(lst, b) = 1 => do acc := acc + 1; end, "
        "  _ => do acc := acc + 2; end "
        "end case; ")));
}

// ROW 5 — the expression `case` (probe y17): the borrow `b` is the arm RESULT
// and is stored in an outer binding that outlives the reassignment.
BEZEL_TEST(consume_site_freeze_case_arm_9576,
           case_expr_arm_result_stored_in_outer_var_is_rejected) {
    const std::string src =
        "module P; "
        "import System; "
        "public class Res "
        "  public N: int := 7; "
        "  public constructor() end constructor; "
        "end Res; "
        "public class Program "
        "  public static method Main(): int "
        "    var a := new Res(); "
        "    var keep: Res? := null; "
        "    for var j in 0..<200 do "
        "      var b := a; "
        "      keep := (case j of 0 => b, _ => b); "
        "      a := new Res(); "
        "    end; "
        "    Console.WriteLine(keep!.N); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectConsumeSiteFreeze(runAotChecked(src));
}

// ROW 6 — the expression `case`: the store is in an arm result.
BEZEL_TEST(consume_site_freeze_case_arm_9576,
           case_expr_arm_call_store_is_rejected) {
    expectConsumeSiteFreeze(runAotChecked(program(
        "var t := (case j of 0 => Util.Keep(lst, b), "
        "                    _ => Util.Keep(lst, b)); ")));
}

// ROW 7 — the expression `case`: the store is in the scrutinee.
BEZEL_TEST(consume_site_freeze_case_arm_9576,
           case_expr_scrutinee_store_is_rejected) {
    expectConsumeSiteFreeze(runAotChecked(program(
        "var t := (case Util.Keep(lst, b) of 1 => 5, _ => 6); ")));
}

// ROW 8 — the expression `case`: the store is in an arm guard.
BEZEL_TEST(consume_site_freeze_case_arm_9576,
           case_expr_guard_store_is_rejected) {
    expectConsumeSiteFreeze(runAotChecked(program(
        "var t := (case j of 0 when Util.Keep(lst, b) = 1 => 5, _ => 6); ")));
}

// ROW 9 — a range bound (`RangeExpr`) is an operand read too.
BEZEL_TEST(consume_site_freeze_case_arm_9576,
           range_bound_store_is_rejected) {
    expectConsumeSiteFreeze(runAotChecked(program(
        "var t := 0; "
        "for var q in 0..<Util.Keep(lst, b) do t := t + q; end; ")));
}

// ROW 10 — a collection-literal element.
BEZEL_TEST(consume_site_freeze_case_arm_9576,
           collection_literal_element_store_is_rejected) {
    expectConsumeSiteFreeze(runAotChecked(program(
        "var q: Array<int> := [Util.Keep(lst, b), 2]; ")));
}

// ROW 11 — a dictionary-literal KEY (the `keys` vector is separate from the
// `elements` vector in the AST).
BEZEL_TEST(consume_site_freeze_case_arm_9576,
           dictionary_literal_key_store_is_rejected) {
    expectConsumeSiteFreeze(runAotChecked(program(
        "var q: Dictionary<int, int> := [Util.Keep(lst, b): 2]; ")));
}

// ROW 12 — a `with` assignment value.
BEZEL_TEST(consume_site_freeze_case_arm_9576,
           with_assignment_value_store_is_rejected) {
    expectConsumeSiteFreeze(runAotChecked(program(
        "var p := new Pt(1, 2); "
        "var w := p with (X := Util.Keep(lst, b)); ")));
}

// ROW 13 — a catch arm's `when` guard (the try walk visited only arm bodies).
BEZEL_TEST(consume_site_freeze_case_arm_9576,
           catch_guard_store_is_rejected) {
    expectConsumeSiteFreeze(runAotChecked(program(
        "try "
        "  throw new Exception(\"x\"); "
        "catch var e: Exception when Util.Keep(lst, b) = 1 => "
        "  acc := acc + 1; "
        "end; ")));
}

// CONTROL (green on the base, named per lane contract §7) — the `if`/`else` twin
// of row 1, which the base already rejects. The `case` rows must produce this
// same verdict. Red under a plausible wrong fix that stops recording the
// IfStmt branch uses.
BEZEL_TEST(consume_site_freeze_case_arm_9576, if_else_twin_stays_rejected) {
    expectConsumeSiteFreeze(runAotChecked(program(
        "if j = 0 then lst.Add(b); else lst.Add(b); end; ")));
}
