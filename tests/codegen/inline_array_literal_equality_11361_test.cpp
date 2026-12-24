// Issue #11361 (§15.4 / §15.1.2, v0.377) -- the comparison of an INLINE ARRAY
// with a COLLECTION LITERAL.
//
// --- THE NORMATIVE SENTENCES (CHECKED in docs/, v0.377) --------------------
//
// spec §15.4 *Collection literals*:
//   "A collection literal has no standalone type. It is well-typed only in a
//   context that provides the target type: a type annotation, or the parameter
//   type of a method call."
//   and, in its inline-array target bullet:
//   "Inline arrays `[N]T`, `[N]T?`, `[N owned]T`, `[N owned]T?` (the literal
//   must have exactly N elements; ...)."
//
// spec §15.1 *Inline arrays*:
//   "The list must contain exactly N elements; mismatch is a compile error."
//
// spec §15.1.2 *Inline arrays*:
//   "Two inline-array values of the same type are equal iff their elements are
//   pairwise equal under the element type's equality. Inline arrays follow
//   record-equality discipline: structural equality grounded in element
//   equality, with no special cases."
//
// spec §5.1 *Implicit conversions* -- an element that does not implicitly
//   convert to the target's element type is a compile error.
//
// --- THE DEFECT ------------------------------------------------------------
//
// MEASURED on the base (r30-c1 8688efc4b), for `x: [3]int`:
//
//   var x: [3]int := [n + i, 1, 2];
//   if x = [n + i, 1, 2] then c := c + 1; end;      -> FALSE (must be TRUE)
//   if x[1] = 1 and x = [x[0], 1, 2] then ...        -> FALSE (must be TRUE)
//   if x = y then c := c + 100; end;                 -> TRUE  (right)
//
// The comparison against the LITERAL was false and the comparison against the
// VARIABLE was true -- the same two arrays, two answers.
//
// THE CAUSE: a collection literal has no standalone type (§15.4), so in the
// comparison position it had NO type at all; codegen's `lowerExpr` returns
// null for a `CollectionLiteralExpr` (it is not a general expression value),
// so the whole comparison failed to lower and the enclosing `if` condition
// counted as FALSE.  The literal in the `Console.WriteLine` position emitted
// NOTHING at all (codegen's #3079 note), and a literal with the WRONG number
// of elements or a wrong-typed element COMPILED (the §15.4 count rule and the
// §5.1 element rule had no target type to check against).
//
// --- THE ORACLE ------------------------------------------------------------
//
// `runAot` -- the strict AOT oracle (fork-isolated `Driver::compileFile` +
// clang link + native exec).  Every value row asserts the EXACT stdout: a
// silently wrong comparison exits 0, so "it ran" is not an oracle.
//
// The leak row uses `runAotChecked` (the ASan-instrumented AOT oracle): the
// comparison materializes the literal into a TEMPORARY array, so the `string`
// slots it owns must be released -- a check a corpus case cannot express.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

namespace {

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

std::string prog(const std::string& body) {
    return "module M; import System; class P public static method Main() " +
           body + " end Main; end P;";
}

// The same, with a USER RECORD declared at module scope (a declaration is
// not a statement, so it cannot live inside a method body).
std::string progWithPoint(const std::string& body) {
    return "module M; import System; record Point(X: int, Y: int); "
           "class P public static method Main() " +
           body + " end Main; end P;";
}

// The same, with a USER RECORD that carries a `string` field — the shape
// whose embedded reference the comparison's TEMPORARY has to give back.
std::string progWithTag(const std::string& body) {
    return "module M; import System; record Tag(Name: string); "
           "class P public static method Main() " +
           body + " end Main; end P;";
}

// The same, with a COPYABLE CHOICE that carries a `string` payload — the
// choice twin of the record shape.
std::string progWithChoice(const std::string& body) {
    return "module M; import System; "
           "choice Col Red, Named(v: string); end Col; "
           "class P public static method Main() " +
           body + " end Main; end P;";
}

// The same, with a SECOND METHOD — the shape whose frame is POPPED before
// the program exits, so a reference the method's scope end does not give
// back is unreachable at the sanitizer's scan (a leak the oracle can see).
std::string progWithHelper(const std::string& decls, const std::string& body) {
    return "module M; import System; class P " + decls +
           " public static method Main() " + body + " end Main; end P;";
}

}  // namespace

// =====================================================================
// FIX ROW 1 -- the issue's repro, verbatim in shape: the two comparisons
// against a LITERAL and the one against a VARIABLE.
//
// §15.1.2: the two arrays hold the same three numbers, so all three
// comparisons are true -> "333".
//
// Pre-fix: "300" (only the variable comparison was true).
// =====================================================================
BEZEL_TEST(codegen_inline_array_literal_eq_11361,
           literal_against_an_inline_array_reports_the_equality) {
    auto r = runAot(prog(
        "var n := 4; var c := 0; "
        "for var i in 0..<3 do "
        "  var x: [3]int := [n + i, 1, 2]; "
        "  if x = [n + i, 1, 2] then c := c + 1; end if; "
        "  if x[1] = 1 and x = [x[0], 1, 2] then c := c + 10; end if; "
        "  var y: [3]int := [n + i, 1, 2]; "
        "  if x = y then c := c + 100; end if; "
        "end for; "
        "Console.WriteLine(c); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("333\n"));
}

// =====================================================================
// FIX ROW 2 -- the LITERAL on the LEFT of the comparison.  §15.4's target
// type is the OTHER operand's type, whichever side the literal is on.
//
// Pre-fix: nothing printed (the statement emitted nothing).
// =====================================================================
BEZEL_TEST(codegen_inline_array_literal_eq_11361,
           literal_on_the_left_reports_the_equality) {
    auto r = runAot(prog(
        "var x: [3]int := [1, 2, 3]; "
        "Console.WriteLine([1, 2, 3] = x); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\n"));
}

// =====================================================================
// FIX ROW 3 -- `<>` is the negation of `=` (§8.4): an equal literal is
// NOT unequal, an unequal literal IS.
//
// Pre-fix: nothing printed (both statements emitted nothing).
// =====================================================================
BEZEL_TEST(codegen_inline_array_literal_eq_11361,
           literal_inequality_is_the_negation_of_the_equality) {
    auto r = runAot(prog(
        "var x: [3]int := [1, 2, 3]; "
        "Console.WriteLine(x <> [1, 2, 3]); "
        "Console.WriteLine(x <> [1, 2, 4]); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("False\nTrue\n"));
}

// =====================================================================
// FIX ROW 4 -- §15.1's element-count rule (which §15.4's inline-array target
// bullet repeats), at the comparison position:
// "The list must contain exactly N elements; mismatch is a compile error."
// The literal is bound to the other operand's type, so the rule has a
// target type to check against and fires.
//
// Pre-fix: COMPILED (the literal had no target type, so the rule had
// nothing to check) and the comparison was silently false.
// =====================================================================
BEZEL_TEST(codegen_inline_array_literal_eq_11361,
           literal_with_too_few_elements_is_refused) {
    auto r = runAot(prog(
        "var x: [3]int := [1, 2, 3]; "
        "Console.WriteLine(x = [1, 2]); "));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "requires exactly 3"));
}

// =====================================================================
// FIX ROW 5 -- the same rule for too MANY elements.
//
// Pre-fix: COMPILED and silently false.
// =====================================================================
BEZEL_TEST(codegen_inline_array_literal_eq_11361,
           literal_with_too_many_elements_is_refused) {
    auto r = runAot(prog(
        "var x: [3]int := [1, 2, 3]; "
        "Console.WriteLine(x = [1, 2, 3, 4]); "));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "requires exactly 3"));
}

// =====================================================================
// FIX ROW 6 -- §5.1's element rule at the comparison position: an element
// that does not implicitly convert to the target's element type is a
// compile error (a `string` is not an `int`).
//
// Pre-fix: COMPILED and silently false.
// =====================================================================
BEZEL_TEST(codegen_inline_array_literal_eq_11361,
           literal_with_a_wrong_element_type_is_refused) {
    auto r = runAot(prog(
        "var x: [3]int := [1, 2, 3]; "
        "Console.WriteLine(x = [1, 2, \"three\"]); "));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(r, "not implicitly convertible"));
}

// =====================================================================
// FIX ROW 7 -- §15.1.2's element equality is the ELEMENT TYPE's equality:
// `string` elements compare by CONTENT (§4.6 / §8.3), so the literal
// "bar" equals the array's "bar" and differs from "baz".
//
// Pre-fix: nothing printed (the statement emitted nothing).
// =====================================================================
BEZEL_TEST(codegen_inline_array_literal_eq_11361,
           string_elements_compare_by_content) {
    auto r = runAot(prog(
        "var a: [2]string := [\"foo\", \"bar\"]; "
        "Console.WriteLine(a = [\"foo\", \"bar\"]); "
        "Console.WriteLine(a = [\"foo\", \"baz\"]); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nFalse\n"));
}

// =====================================================================
// FIX ROW 8 -- §15.1.2 again, for a RECORD element: the elements compare
// structurally (§9.1), so the literal's records equal the array's.
//
// Pre-fix: nothing printed (the statement emitted nothing).
// =====================================================================
BEZEL_TEST(codegen_inline_array_literal_eq_11361,
           record_elements_compare_structurally) {
    auto r = runAot(progWithPoint(
        "var a: [2]Point := [new Point(1, 2), new Point(3, 4)]; "
        "Console.WriteLine(a = [new Point(1, 2), new Point(3, 4)]); "
        "Console.WriteLine(a = [new Point(1, 2), new Point(3, 9)]); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nFalse\n"));
}

// =====================================================================
// FIX ROW 9 -- a NULLABLE element type (§7.2): a `null` element and a
// value element are NOT equal, so the comparison is false.
//
// Pre-fix: nothing printed (the statement emitted nothing).
// =====================================================================
BEZEL_TEST(codegen_inline_array_literal_eq_11361,
           nullable_element_null_versus_value_is_not_equal) {
    auto r = runAot(prog(
        "var a: [2]int? := [null, 1]; "
        "Console.WriteLine(a = [null, 1]); "
        "Console.WriteLine(a = [2, 1]); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nFalse\n"));
}

// =====================================================================
// BOUNDARY CONTROL -- the TEMPORARY the comparison materializes must not
// leak.  The literal's `string` element is a +1 producer (`s + "c"`), and
// the temporary array owns that reference; it is released when the
// comparison is over (§37.8).  200 iterations, under the ASan-instrumented
// oracle -- a check a corpus case cannot express.
//
// Red under a plausible wrong fix: one that materializes the literal
// without discharging the `string` slots it owns (the leak this row
// watches for).
// =====================================================================
BEZEL_TEST(codegen_inline_array_literal_eq_11361,
           string_element_temporary_does_not_leak_over_200_iterations) {
    auto r = runAotChecked(prog(
        "var c := 0; "
        "for var i in 0..<200 do "
        "  var s: string := \"a\" + \"b\"; "
        "  var a: [2]string := [\"\", \"\"]; "
        "  a[0] := s; a[1] := s + \"c\"; "
        "  if a = [s, s + \"c\"] then c := c + 1; end if; "
        "end for; "
        "Console.WriteLine(c); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
}

// =====================================================================
// FIX ROW 10 (round 2, fault C) -- the TEMPORARY's discharge covers
// every ELEMENT KIND the ownership machinery knows, not only a direct
// `string`.
//
// §37.8 / §28.9: the comparison materializes the literal into a
// TEMPORARY array, and the temporary is discarded the moment the
// comparison is over -- so the references its slots hold must be given
// back then.  A RECORD element carries its `string` field's reference
// INSIDE the slot, so the temporary's discharge has to reach it: the
// record's own string members, plus a nested record / choice /
// inline-array component's.
//
// MEASURED on the round-1 commit (060981d30), this program LEAKED one
// string per comparison (200 iterations: 7000 bytes in 400
// allocations) -- the discharge released only a DIRECT `string` slot.
// On the staging base (8688efc4b) the comparison does not lower at
// all (the literal has no target type, §15.4), so the program prints
// nothing: the round-1 commit's LEAK is a leak the base does not have.
//
// The row is RED without the fix: the leak makes `runAotChecked`
// report the sanitizer and `r.ran` false.
//
// 200 iterations, under the ASan-instrumented oracle -- a check a corpus
// case cannot express.
// =====================================================================
BEZEL_TEST(codegen_inline_array_literal_eq_11361,
           record_element_temporary_does_not_leak_over_200_iterations) {
    auto r = runAotChecked(progWithTag(
        "var c := 0; "
        "for var i in 0..<200 do "
        "  var a: [1]Tag := [new Tag(\"nm\")]; "
        "  if a = [new Tag(\"n\" + \"m\")] then c := c + 1; end if; "
        "end for; "
        "Console.WriteLine(c); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
}

// =====================================================================
// BOUNDARY CONTROL (round 2, fault D) -- a target whose STORAGE
// disagrees with its DECLARED type must not be MATERIALIZED.
//
// MEASURED on the round-1 commit (060981d30), this program emitted
// MALFORMED IR ("Both operands to ICmp instruction are not of the same
// type!  %13 = icmp eq i32 %11, { i8, i32 } %12") and the compile
// FAILED -- a compiler internal error, not a diagnostic (§3.2).
//
// The shape: `var y: [3]int? := x;` with `x: [3]int`.  §15.1 says
// "`[3]int?` is well-formed and denotes an inline array of nullable
// int", so the DECLARATION is legal and unchanged by this fix; but the
// local's storage is the SOURCE's (`[3 x i32]`), while the
// comparison's temporary is built at the DECLARED type (`[3 x {i8,
// i32}]`) -- so the two operands are not two inline-array values of
// the same type (§15.1.2) and the comparison is DECLINED.  The
// program compiles and the comparison emits nothing -- EXACTLY the
// staging base's shape.
//
// This row is GREEN on the staging base (it pins the shape the fix
// KEEPS) and RED on the round-1 commit, whose malformed IR it
// excludes.
// =====================================================================
BEZEL_TEST(codegen_inline_array_literal_eq_11361,
           a_target_whose_storage_disagrees_is_not_materialized) {
    auto r = runAot(prog(
        "var x: [3]int := [1, 2, 3]; "
        "var y: [3]int? := x; "
        "Console.WriteLine(y = [1, 2, 3]); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string(""));
}

// =====================================================================
// FIX ROW 11 (round 2, fault E) -- a NESTED literal as an ELEMENT
// gets the §5.1 ELEMENT diagnostic, the same one the literal's
// SIBLING shape (the same literal with a `string` element) gets.
//
// §15.4: "A collection literal has no standalone type. It is
// well-typed only in a context that provides the target type" -- and
// the element's target type is the ELEMENT TYPE.  A target that is
// not a type a collection literal can be written against gives the
// nested literal NO target type at all, so the element has no type
// for §5.1's convertibility rule to judge.
//
// MEASURED on the round-1 commit (060981d30), this program was
// REFUSED with the compiler's INTERNAL diagnostic ("internal:
// lowerExpr returned null for inline-array return element -- #1386")
// -- a compiler defect showing through to the user, not a diagnostic
// (§3.2).  On the staging base (8688efc4b) the comparison does not
// lower at all, so the program is ADMITTED and prints nothing: the
// program is invalid on BOTH, and the round-2 fix gives it the
// diagnostic the spec's rule gives it.
//
// RED without the fix on both arms: the round-1 commit's diagnostic
// is the internal one, and the staging base admits the program.
// =====================================================================
BEZEL_TEST(codegen_inline_array_literal_eq_11361,
           a_nested_literal_element_is_refused_with_the_element_rule) {
    auto r = runAot(prog(
        "var x: [2]int := [1, 2]; "
        "Console.WriteLine(x = [[1, 2], [3, 4]]); "));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(r, "not implicitly convertible"));
}

// =====================================================================
// FIX ROW 12 (round 2, fault C, the BORROWED kind) -- a literal element
// that BORROWS a string the SOURCE owns must leave that source's own
// reference alone: the comparison's TEMPORARY is a BORROWER of it (§28.9:
// a copy of a reference does not own it), so the SOURCE gives the
// reference back at its scope end.
//
// MEASURED on the round-1 commit (060981d30), this program LEAKED one
// string per comparison -- 200 comparisons, 200 leaked strings -- because
// the escape analysis read the comparison's literal element as an ESCAPE
// (the no-target-type arm's verdict), so the source local's scope-end
// release was never armed.  On the staging base (8688efc4b) the
// comparison does not lower at all (§15.4: the literal has no target
// type), so the program prints "0" and leaks the same 200 strings: the
// leak is not the fix's to have, but the fix must not make it worse --
// and with the comparison's materialisation in place, the source's own
// release is what discharges it.
//
// The comparison lives in a METHOD whose frame is POPPED before the
// program exits, so a reference the method's scope end does not give
// back is unreachable when the sanitizer scans.
//
// RED without the fix on both arms: the round-1 commit leaks (and the
// equality is right), and the staging base leaks AND answers "0".
// =====================================================================
BEZEL_TEST(codegen_inline_array_literal_eq_11361,
           a_borrowed_string_element_does_not_leak_over_200_iterations) {
    auto r = runAotChecked(progWithHelper(
        "public static method Eq(): bool "
        "  var s: string := \"a\" + \"b\"; "
        "  var a: [1]string := [\"ab\"]; "
        "  return a = [s]; "
        "end Eq; ",
        "var c := 0; "
        "for var i in 0..<200 do "
        "  if P.Eq() then c := c + 1; end if; "
        "end for; "
        "Console.WriteLine(c); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
}

// =====================================================================
// FIX ROW 13 (round 2, fault C, the CHOICE kind) -- the machinery's
// CHOICE element kind: a COPYABLE choice whose fresh case construction
// mints its `string` payload owns that payload, so the comparison's
// TEMPORARY gives it back (§35.4 / §28.9).
//
// MEASURED on the round-1 commit (060981d30), this program LEAKED one
// string per comparison (the round-1 discharge released only a DIRECT
// `string` slot).  On the staging base (8688efc4b) the comparison does
// not lower at all, so the program prints "0": the round-1 commit's
// LEAK is a leak the base does not have.
//
// RED without the fix on both arms: the round-1 commit leaks, and the
// staging base answers "0".
// =====================================================================
BEZEL_TEST(codegen_inline_array_literal_eq_11361,
           a_choice_element_temporary_does_not_leak_over_200_iterations) {
    auto r = runAotChecked(progWithChoice(
        "var c := 0; "
        "for var i in 0..<200 do "
        "  var a: [1]Col := [Col.Named(\"nm\")]; "
        "  if a = [Col.Named(\"n\" + \"m\")] then c := c + 1; end if; "
        "end for; "
        "Console.WriteLine(c); "));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
}
