// Codegen — indexing the RESULT of a `??` over a nullable inline array
// (§7.7 / §15.1 / §15.1.2, v0.377, #11432).
//
// THE DEFECT. `lowerCoalesce` (LlvmBackend_Exprs2.cpp) decides the JOIN's
// shape from the left operand's type: a nullable VALUE type (`int?`, a
// record?, a choice?) takes the nullable-value path — the tagged
// `{i8 hasValue; T}` carrier is unwrapped, the right operand runs only on
// the null path (§7.7 *Evaluation*: "the right operand is evaluated only
// when the left operand's value is `null`"), and the two arms are joined at
// the PAYLOAD type (§7.7's typing rule: "the result type is `T` when the
// right operand is non-nullable").
//
// A NULLABLE INLINE ARRAY was not in that set: `isNullableValueTy` names the
// primitives, the enums, the records, the choices and the value builtins —
// NOT the inline array. So the coalesce over `i?.F` (a null-conditional read
// of an inline-array member; §7.5: "The result type is always nullable")
// fell through to the #1045 arm — "the left operand can never be null … the
// result is always the left operand and the rhs is dead" — a premise FALSE
// for that carrier. TWO defects, ONE cause:
//
//   * the RIGHT OPERAND was never evaluated, so the null path produced the
//     carrier's ZERO payload — a silently wrong value (an all-zero array)
//     and a SEGV when a slot of it was read as a `string`;
//   * the coalesce's VALUE was the carrier, not the array, so §15.1.2's
//     index read had no array to GEP into: the whole read returned null —
//     the #1386 internal diagnostic in an argument position ("internal:
//     lowerExpr returned null for call argument in buildOrderedArgs"), a
//     DROPPED statement (a silently wrong value) in a return position.
//
// MEASURED on this fix's parent (51cdea943), the issue's own repro
// (`var q := i?.F ?? Mk(k); return q[1].Length;`) COMPILED with the #1386
// diagnostic and the neighbour rows printed 0 where §7.7/§15.1.2 require the
// array's own value.
//
// THE FIX. Two halves, one in each compiler stage:
//
//   * the SEMA decides §7.7's typing rule for the join's right operand. A
//     COLLECTION LITERAL right operand has no type of its own (§15.4: "A
//     collection literal has no standalone type. It is well-typed only in a
//     context that provides the target type"), so the join's payload type is
//     given to it — and the checks that already decide a literal at an
//     inline-array target (the per-element §5.1 convertibility and the
//     §15.4 element count) run with their own messages. A right operand of
//     ANOTHER type is refused by the §5.1 assignability check, which now
//     reaches an inline-array target ("[3]int and [4]int are distinct types
//     that do not interconvert", §15.1). Before that, an ill-typed right
//     operand was ACCEPTED and codegen either built a PHI with mismatched
//     incoming types (malformed IR) or wrote the elements of one type into
//     the slots of another (a heap corruption);
//   * the CODEGEN's nullable-value gate admits the nullable inline array, so
//     the join is built at the payload type and the right operand runs only
//     on the null path. The index read then reaches the ordinary value-base
//     arm — the #6236 spill ("lower it, spill to an entry alloca, GEP into
//     the spill"), the same mechanism the CALL-RESULT twin (`Mk(7)[1]`) and
//     the CONDITIONAL-EXPRESSION twin (`(if b then Mk(7) else Mk(8))[1]`) take.
//
// The right operand's own references are LENT to the join (§37.8 / §37.6
// K8.1): a local read keeps its own reference and a call result gives its
// references back at the end of the full expression — the rule the
// conditional expression's arms take (`carriesOwnSlots`: "a conditional: its
// arms each left `lowerExpr` on their own"). A COLLECTION LITERAL gives its
// own references back the same way (`inlineArrayLiteralLeaving`), so one
// owner per slot, whatever the arm. The leak rows below pin it.
//
// §15.1: "Inline arrays themselves do not have a nullable form: `([3]int)?`
// is not admitted" — the nullable form of the coalesce's LEFT operand is the
// `?.` access's carrier, which §7.5 produces ("The result type is always
// nullable"); the coalesce's RESULT is the bare array (§7.7: "the result
// type is `T` when the right operand is non-nullable"), which §15.1 admits
// ("the array as a whole always has a value").
//
// Rows run under runAot (the strict AOT oracle). The leak rows run under
// runAotChecked (the ASan/LSan memory net) because the slot discipline of
// the join's arms is the part a value-only row cannot see.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The class the rows read: an inline array member of every element kind the
// matrix covers.
const char* kPrelude =
    "module M; "
    "import System; "
    "public record Rec(S: string); "
    "public class Item "
    "  public N: int := 0; "
    "  public constructor(n: int) N := n; end constructor; "
    "end Item; "
    "public class H "
    "  public F: [2]string := [\"h\", \"ii\"]; "
    "  public G: [2]int := [10, 20]; "
    "  public B: [2]bool := [false, true]; "
    "  public L: [2]long := [11L, 12L]; "
    "  public R2: [2]Rec := [new Rec(\"x\"), new Rec(\"yy\")]; "
    "  public N: [2]int? := [1, null]; "
    "end H; "
    "public class HC "
    "  public C: [2]Item; "
    "  public constructor(a: Item, b: Item) C := [a, b]; end constructor; "
    "end HC; "
    "public class Program "
    "  public static method Mk(k: int): [2]string => [$\"a{k}\", $\"bb{k}\"]; "
    "  public static method Mki(k: int): [2]int => [k, k + 1]; "
    "  public static method MkLong(k: int): [2]long => [k, k + 1]; "
    "  public static method MkBool(k: int): [2]bool => [k > 0, k > 1]; "
    "  public static method MkRec(k: int): [2]Rec => "
    "    [new Rec($\"r{k}\"), new Rec($\"rr{k}\")]; "
    "  public static method MkNull(k: int): [2]int? => [k, null]; "
    "  public static method L(s: string): int => s.Length; "
    "  public static method Li(n: int): int => n; ";

std::string runStdout(const std::string& src) {
    auto r = runAot(src);
    return r.ran ? r.stdoutText : std::string("<did-not-run>");
}

}  // namespace

// §7.7 / §15.1.2: the issue's own repro. The left operand is null, so the
// right operand runs (§7.7 *Evaluation*) and the index reads the RIGHT
// arm's slot 1 — "bb7", whose length is 3.
//
// Pre-fix the whole read dropped: the compiler reported #1386 ("internal:
// lowerExpr returned null for call argument in buildOrderedArgs") and the
// program printed 0.
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           issue_repro_index_over_coalesce_spec_15_1_2) {
    BEZEL_EXPECT_EQ(runStdout(
        std::string(kPrelude) +
        "  static method Work(): int "
        "    var i: H? := null; "
        "    var q := i?.F ?? Mk(7); "
        "    return q[1].Length; "
        "  end Work; "
        "  public static method Main(): int "
        "    Console.WriteLine(Work()); "
        "    return 0; "
        "  end Main; "
        "end Program;"),
        "3\n");
}

// §7.7 / §15.1.2: the same shape with a PRESENT left operand — the join takes
// the left arm and the index reads the FIELD's slot 1 ("ii", length 2).
// Pre-fix this printed 0 as well (the carrier, not the array, reached the
// index read).
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           present_left_index_over_coalesce_spec_15_1_2) {
    BEZEL_EXPECT_EQ(runStdout(
        std::string(kPrelude) +
        "  static method Work(): int "
        "    using var c := new H(); "
        "    var i: H? := c; "
        "    var q := i?.F ?? Mk(7); "
        "    return q[1].Length; "
        "  end Work; "
        "  public static method Main(): int "
        "    Console.WriteLine(Work()); "
        "    return 0; "
        "  end Main; "
        "end Program;"),
        "2\n");
}

// §15.1 / §15.1.2: the index read over the join for every element kind the
// matrix covers — the value types (int, long, bool), the runtime-managed
// reference (string), the class-typed element (a borrow, §15.1) and the
// nullable element.
//
// The class-typed row uses a borrow the program owns elsewhere (§15.1: "the
// initializer expressions must be borrows of class instances already owned
// elsewhere"), so the element's own field is read through the borrow.
//
// The RECORD-typed element (`[2]Rec`, a record that holds a string) is in
// the lane's probe matrix and NOT in this row: an inline array whose ELEMENT
// is a record keeps the walk-gated release of #5357 until the aggregate step
// of #9543 gives it the same rule (LlvmBackend_LocalDisposal.cpp's comment),
// so the record case's scope-end release is not registered for a join's
// initializer — a PRE-EXISTING gap that the conditional-expression twin
// shares (`var q := (if b then MkRec(7) else MkRec(8));` leaks the same way
// on this fix's parent). The VALUE the join produces is right in both cases;
// only the reclamation is missing, and it is missing in the twin too.
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           element_kinds_index_over_coalesce_spec_15_1_2) {
    BEZEL_EXPECT_EQ(runStdout(
        std::string(kPrelude) +
        "  static method Work(): int "
        "    using var x := new Item(70); "
        "    using var y := new Item(80); "
        "    using var hc := new HC(x, y); "
        "    var h: HC? := hc; "
        "    var i: H? := null; "
        "    var a := i?.G ?? Mki(7); "
        "    var b := i?.L ?? MkLong(7); "
        "    var c := i?.B ?? MkBool(7); "
        "    var d := i?.F ?? Mk(7); "
        "    var f := i?.N ?? MkNull(7); "
        "    var g := h?.C ?? [x, y]; "
        "    Console.WriteLine($\"int={a[1]}\"); "
        "    Console.WriteLine($\"long={b[1]}\"); "
        "    Console.WriteLine($\"bool={c[0]}\"); "
        "    Console.WriteLine($\"str={d[1].Length}\"); "
        "    Console.WriteLine($\"nul={f[0]}\"); "
        "    Console.WriteLine($\"cls={g[1].N}\"); "
        "    return 0; "
        "  end Work; "
        "  public static method Main(): int "
        "    Console.WriteLine(Work()); "
        "    return 0; "
        "  end Main; "
        "end Program;"),
        "int=8\nlong=8\nbool=True\nstr=3\nnul=7\ncls=80\n0\n");
}

// §7.7 / §15.4: the right operand's three forms — a CALL result, a LOCAL
// and a COLLECTION LITERAL (§15.4: "A collection literal has no standalone
// type. It is well-typed only in a context that provides the target type" —
// here the join's own result type). All three read the same slot, so the
// three answers agree.
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           right_operand_forms_spec_7_7) {
    BEZEL_EXPECT_EQ(runStdout(
        std::string(kPrelude) +
        "  static method Work(): int "
        "    var i: H? := null; "
        "    var r := Mk(7); "
        "    var a := i?.F ?? Mk(7); "
        "    var b := i?.F ?? r; "
        "    var c := i?.F ?? [\"p\", \"qq\"]; "
        "    return a[1].Length + b[1].Length + c[1].Length; "
        "  end Work; "
        "  public static method Main(): int "
        "    Console.WriteLine(Work()); "
        "    return 0; "
        "  end Main; "
        "end Program;"),
        "8\n");
}

// §15.1.2: the index is an EXPRESSION, not a constant — the GEP index is the
// lowered index value, so a computed index reads the right slot.
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           variable_index_over_coalesce_spec_15_1_2) {
    BEZEL_EXPECT_EQ(runStdout(
        std::string(kPrelude) +
        "  static method Work(): int "
        "    var i: H? := null; "
        "    var q := i?.G ?? Mki(7); "
        "    var k := 1; "
        "    return q[k]; "
        "  end Work; "
        "  public static method Main(): int "
        "    Console.WriteLine(Work()); "
        "    return 0; "
        "  end Main; "
        "end Program;"),
        "8\n");
}

// §15.1.2 / §31.4: the bounds check still raises over the join's result —
// the read is the ordinary one now, so the out-of-range index raises
// IndexOutOfRangeException ("array or string index out of bounds", §31.4's
// standard exception tree) as it does over a place base; the row CATCHES it
// with the §31.2 `try`/`catch` form. Pre-fix the read dropped before
// reaching the check, so the program printed 0.
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           out_of_range_over_coalesce_raises_spec_31_4) {
    auto r = runAot(
        std::string(kPrelude) +
        "  static method Work(): int "
        "    var i: H? := null; "
        "    var q := i?.G ?? Mki(7); "
        "    try "
        "      var bad := q[9]; "
        "      return 1; "
        "    catch "
        "      var e: IndexOutOfRangeException => return 42; "
        "    end; "
        "  end Work; "
        "  public static method Main(): int "
        "    return Work(); "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 42);
}

// §15.1.2: the index over the join in an ARGUMENT position — the #1386
// shape of the issue ("internal: lowerExpr returned null for call
// argument in buildOrderedArgs"). Pre-fix the program did not compile at
// all; now the argument carries the slot's value.
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           argument_position_over_coalesce_spec_15_1_2) {
    BEZEL_EXPECT_EQ(runStdout(
        std::string(kPrelude) +
        "  static method Work(): int "
        "    var i: H? := null; "
        "    var q := i?.G ?? Mki(7); "
        "    return Li(q[1]); "
        "  end Work; "
        "  public static method Main(): int "
        "    Console.WriteLine(Work()); "
        "    return 0; "
        "  end Main; "
        "end Program;"),
        "8\n");
}

// §15.1.2 / §21.2: the index over the join in a CONDITION position (the
// `if` STATEMENT's condition, §21.2). Pre-fix the condition read a dropped
// value, so the branch was not taken.
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           condition_position_over_coalesce_spec_15_1_2) {
    BEZEL_EXPECT_EQ(runStdout(
        std::string(kPrelude) +
        "  static method Work(): int "
        "    var i: H? := null; "
        "    var q := i?.G ?? Mki(7); "
        "    if q[1] > 0 then return 1; end if; "
        "    return 0; "
        "  end Work; "
        "  public static method Main(): int "
        "    Console.WriteLine(Work()); "
        "    return 0; "
        "  end Main; "
        "end Program;"),
        "1\n");
}

// §15.1.2 / §18.5: the index over the join inside an INTERPOLATION (the
// interpolated-string form, §18.5) — the #1386 placeholder shape ("lowerExpr
// returned null for interpolated-string expression part"), which rendered `0`
// beside a correct value.
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           interpolation_position_over_coalesce_spec_15_1_2) {
    BEZEL_EXPECT_EQ(runStdout(
        std::string(kPrelude) +
        "  static method Work(): int "
        "    var i: H? := null; "
        "    var q := i?.G ?? Mki(7); "
        "    Console.WriteLine($\"v={q[1]}\"); "
        "    return 0; "
        "  end Work; "
        "  public static method Main(): int "
        "    Console.WriteLine(Work()); "
        "    return 0; "
        "  end Main; "
        "end Program;"),
        "v=8\n0\n");
}

// §7.7 / §17.2: the CHAIN. `a ?? b ?? c` is right-associative (§17.2), so
// the middle operand is the inner join — a coalesce over a nullable inline
// array whose own right operand is the call. The chain reads the inner
// join's result.
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           chain_over_nullable_inline_arrays_spec_7_7) {
    BEZEL_EXPECT_EQ(runStdout(
        std::string(kPrelude) +
        "  static method Work(): int "
        "    var i: H? := null; "
        "    var j: H? := null; "
        "    var q := i?.G ?? j?.G ?? Mki(7); "
        "    return q[1]; "
        "  end Work; "
        "  public static method Main(): int "
        "    Console.WriteLine(Work()); "
        "    return 0; "
        "  end Main; "
        "end Program;"),
        "8\n");
}

// §7.7 *Evaluation*: the right operand runs EXACTLY ONCE, and only when the
// left is null. The maker counts its own calls, so the count is the
// evaluation count — the base's join never ran it (the count read 0) and the
// value it produced was the carrier's zero payload.
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           right_operand_runs_once_spec_7_7) {
    BEZEL_EXPECT_EQ(runStdout(
        "module M; "
        "import System; "
        "public class H public F: [2]string := [\"h\", \"ii\"]; end H; "
        "public class Program "
        "  public static Calls: int := 0; "
        "  public static method Mk(k: int): [2]string "
        "    Calls += 1; "
        "    return [$\"a{k}\", $\"bb{k}\"]; "
        "  end Mk; "
        "  static method Work(): int "
        "    var i: H? := null; "
        "    var q := i?.F ?? Mk(7); "
        "    Console.WriteLine(Program.Calls); "
        "    return q[1].Length; "
        "  end Work; "
        "  public static method Main(): int "
        "    Console.WriteLine(Work()); "
        "    return 0; "
        "  end Main; "
        "end Program;"),
        "1\n3\n");
}

// §15.1.2 / §37.8: the join bound to a LOCAL and then indexed — the local's
// slot holds the join's value, and the index read is over that place. Pre-fix
// the local's slot held the carrier, so the read dropped.
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           local_bound_join_indexed_spec_15_1_2) {
    BEZEL_EXPECT_EQ(runStdout(
        std::string(kPrelude) +
        "  static method Work(): int "
        "    var i: H? := null; "
        "    var q := i?.F ?? Mk(7); "
        "    var s := q; "
        "    return s[1].Length; "
        "  end Work; "
        "  public static method Main(): int "
        "    Console.WriteLine(Work()); "
        "    return 0; "
        "  end Main; "
        "end Program;"),
        "3\n");
}

// §7.4: the §7.4 refusal is NOT widened by this fix — an index over a
// NULLABLE receiver still requires the narrowing §7.4 names ("indexing on a
// nullable value requires narrowing it to non-null first"). This is the
// boundary control: a fix that made the `?.` result's index read directly
// would make this program compile, and the row would go red.
//
// `runAot` reports `ran == false` for a program the compiler REJECTED, so the
// oracle is `!ran`.
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           nullable_index_still_refused_spec_7_4) {
    auto r = runAot(
        std::string(kPrelude) +
        "  static method Work(): int "
        "    using var c := new H(); "
        "    var i: H? := c; "
        "    return L(i?.F[1]); "
        "  end Work; "
        "  public static method Main(): int "
        "    return Work(); "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(!r.ran);
}

// §37.8 / §37.6 K8.1: the join's arms' own references. The right operand is
// a CALL result whose array of strings holds one reference per slot; the
// join takes the VALUE, and the call's references are given back at the end
// of the full expression (K8.1) — the rule the conditional expression's arms
// take. The loop makes a per-iteration leak visible; pre-fix the loop
// SEGVed on the carrier's zero payload, and an earlier revision of this fix
// leaked 6400 bytes in 200 allocations (the two strings of each call).
//
// This row runs under runAotChecked (the ASan/LSan memory net): a value
// row cannot see a leak.
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           join_arms_release_their_references_spec_37_8) {
    auto r = runAotChecked(
        "module M; "
        "import System; "
        "public class H public F: [2]string := [\"h\", \"ii\"]; end H; "
        "public class Program "
        "  public static method Mk(k: int): [2]string => [$\"a{k}\", $\"bb{k}\"]; "
        "  static method Work(k: int): int "
        "    var i: H? := null; "
        "    var q := i?.F ?? Mk(k); "
        "    return q[1].Length; "
        "  end Work; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var n in 0..199 do "
        "      t += Work(n); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "890\n");
}

// ---------------------------------------------------------------------------
// Round 2 (the review's F1/F4): the REFUSAL of an ill-typed right operand is
// the SEMA's, and the literal's own references are given back.
// ---------------------------------------------------------------------------

// The issue's own program, VERBATIM (its `H` holds ["h", "i"]), with the
// receiver PRESENT: §7.7 takes the LEFT arm — `i?.F` is `["h", "i"]`, the
// index [1] reads "i" (length 1), and `1 + m` = 2.
//
// The issue's own "expected 3" is WRONG: it is neither the present-left
// answer (2) nor the null-left one (4 — `Mk(1)` is ["a1", "bb1"] and "bb1"
// has THREE characters). This row pins the spec-correct value.
//
// Pre-fix the program did not compile at all: the compiler reported the
// #1386 internal diagnostic ("internal: lowerExpr returned null for call
// argument in buildOrderedArgs").
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           issue_repro_present_prints_2_spec_7_7) {
    BEZEL_EXPECT_EQ(runStdout(
        "module M; "
        "import System; "
        "public class H "
        "  public F: [2]string := [\"h\", \"i\"]; "
        "end H; "
        "public class Program "
        "  public static method L(s: string): int => s.Length; "
        "  public static method Mk(k: int): [2]string => [$\"a{k}\", $\"bb{k}\"]; "
        "  static method Work(k: int): int "
        "    using var c := new H(); "
        "    var i: H? := c; "
        "    var m := L((i?.F ?? Mk(k))[1]); "
        "    return 1 + m; "
        "  end Work; "
        "  public static method Main(): int "
        "    Console.WriteLine(Work(1)); "
        "    return 0; "
        "  end Main; "
        "end Program;"),
        "2\n");
}

// The issue's own program with the receiver NULL: §7.7's right arm runs, and
// the index reads `Mk(1)`'s slot 1 — "bb1", three characters — so `1 + m` = 4.
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           issue_repro_null_prints_4_spec_7_7) {
    BEZEL_EXPECT_EQ(runStdout(
        "module M; "
        "import System; "
        "public class H "
        "  public F: [2]string := [\"h\", \"i\"]; "
        "end H; "
        "public class Program "
        "  public static method L(s: string): int => s.Length; "
        "  public static method Mk(k: int): [2]string => [$\"a{k}\", $\"bb{k}\"]; "
        "  static method Work(k: int): int "
        "    var i: H? := null; "
        "    var m := L((i?.F ?? Mk(k))[1]); "
        "    return 1 + m; "
        "  end Work; "
        "  public static method Main(): int "
        "    Console.WriteLine(Work(1)); "
        "    return 0; "
        "  end Main; "
        "end Program;"),
        "4\n");
}

// §7.7 / §5.1 / §15.4: a COLLECTION LITERAL whose elements are not
// convertible to the payload's element type is REFUSED — the same §5.1
// message `var x: [2]string := [1, 2];` gets.
//
// Pre-fix the program COMPILED and the `int`s were written into the
// payload's `string` slots: the program SEGFAULTed (a SEGV in
// `bz_string_retain` under forced ASan) — a memory error the base did not
// have.
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           ill_typed_literal_element_refused_spec_5_1) {
    auto r = runAot(
        std::string(kPrelude) +
        "  static method Work(): int "
        "    var i: H? := null; "
        "    var q := i?.F ?? [1, 2]; "
        "    return q[1].Length; "
        "  end Work; "
        "  public static method Main(): int "
        "    return Work(); "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(!r.ran);
}

// §15.1 / §15.4: the literal must contain EXACTLY N elements — the count is
// part of the type. The same §15.4 message `var x: [2]string := ["a","b","c"];`
// gets.
//
// Pre-fix the program compiled and the third element was dropped (the
// program printed "b" — a silently wrong value).
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           ill_typed_literal_count_refused_spec_15_4) {
    auto r = runAot(
        std::string(kPrelude) +
        "  static method Work(): int "
        "    var i: H? := null; "
        "    var q := i?.F ?? [\"a\", \"b\", \"c\"]; "
        "    return q[1].Length; "
        "  end Work; "
        "  public static method Main(): int "
        "    return Work(); "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(!r.ran);
}

// §7.7 / §5.1: a right operand of ANOTHER type is refused — a `string` is
// not convertible to `[2]string` (§5.1's conversion list has no row that
// reaches an inline array, a value type that implements no interface).
//
// Pre-fix the program compiled and printed nothing.
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           ill_typed_string_right_operand_refused_spec_7_7) {
    auto r = runAot(
        std::string(kPrelude) +
        "  static method Work(): int "
        "    var i: H? := null; "
        "    var q := i?.F ?? \"zz\"; "
        "    return q[1].Length; "
        "  end Work; "
        "  public static method Main(): int "
        "    return Work(); "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(!r.ran);
}

// §7.7 / §5.1: the same, for an `int` right operand.
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           ill_typed_int_right_operand_refused_spec_7_7) {
    auto r = runAot(
        std::string(kPrelude) +
        "  static method Work(): int "
        "    var i: H? := null; "
        "    var q := i?.F ?? 5; "
        "    return q[1].Length; "
        "  end Work; "
        "  public static method Main(): int "
        "    return Work(); "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(!r.ran);
}

// §15.1: "[3]int and [4]int are distinct types that do not interconvert" —
// a `[3]string` right operand is not convertible to the `[2]string` payload.
//
// Pre-fix the program compiled and the join's two arms were at different
// types (a PHI with mismatched incoming types — malformed IR, which the
// compiler's own verifier rejects).
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           ill_typed_other_extent_right_operand_refused_spec_15_1) {
    auto r = runAot(
        "module M; "
        "import System; "
        "public class H "
        "  public F: [2]string := [\"h\", \"ii\"]; "
        "end H; "
        "public class Program "
        "  public static method Mk3(k: int): [3]string => "
        "    [$\"a{k}\", $\"b{k}\", $\"c{k}\"]; "
        "  static method Work(): int "
        "    var i: H? := null; "
        "    var q := i?.F ?? Mk3(7); "
        "    return q[1].Length; "
        "  end Work; "
        "  public static method Main(): int "
        "    return Work(); "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(!r.ran);
}

// §7.7 *Evaluation*: with a PRESENT left operand "the right operand
// expression does not run at all, and none of its calls, allocations, side
// effects, or faults occur" — so the `throw` fallback never fires and the
// join's value is the left operand's array.
//
// Pre-fix the program compiled with the #3079 internal warning and printed
// nothing (the read dropped).
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           throw_right_operand_does_not_run_when_present_spec_7_7) {
    BEZEL_EXPECT_EQ(runStdout(
        std::string(kPrelude) +
        "  static method Work(): int "
        "    using var c := new H(); "
        "    var i: H? := c; "
        "    var q := i?.F ?? throw new InvalidOperationException(\"no array\"); "
        "    return q[1].Length; "
        "  end Work; "
        "  public static method Main(): int "
        "    Console.WriteLine(Work()); "
        "    return 0; "
        "  end Main; "
        "end Program;"),
        "2\n");
}

// §7.7: the `throw` fallback FIRES when the left operand is null — "this is
// what makes `LoadConfig() ?? throw new InvalidOperationException("no
// config")` a fallback rather than an unconditional raise".
//
// The raise escapes `Main`, so the program exits with the uncaught-exception
// code 70 (§33.3: "an exception escaping `Main` … produces exit code 70").
//
// Pre-fix the program printed nothing and exited 0 (the raise never ran).
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           throw_right_operand_raises_when_null_spec_7_7) {
    auto r = runAot(
        std::string(kPrelude) +
        "  static method Work(): int "
        "    var i: H? := null; "
        "    var q := i?.F ?? throw new InvalidOperationException(\"no array\"); "
        "    return q[1].Length; "
        "  end Work; "
        "  public static method Main(): int "
        "    return Work(); "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 70);
}

// §7.7 typing: the right operand may be `T?` ("the right operand must be
// implicitly convertible (§5.1) to `T` or to `T?`"), and then the result type
// is `T?` ("the result type is `T?` when the right operand is nullable"). The
// right operand RUNS when the left is null and gives its value.
//
// Pre-fix the program printed "null" — the right operand was dead (the very
// defect the issue is about).
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           nullable_right_operand_gives_its_value_spec_7_7) {
    BEZEL_EXPECT_EQ(runStdout(
        std::string(kPrelude) +
        "  static method Work(): int "
        "    using var c := new H(); "
        "    var i: H? := null; "
        "    var j: H? := c; "
        "    var q := i?.F ?? j?.F; "
        "    if q is not null then "
        "      return q![1].Length; "
        "    end if; "
        "    return 0; "
        "  end Work; "
        "  public static method Main(): int "
        "    Console.WriteLine(Work()); "
        "    return 0; "
        "  end Main; "
        "end Program;"),
        "2\n");
}

// §37.8 / §37.6 K8.1: the COLLECTION LITERAL's own references are given back
// at the end of the full expression — one owner per slot, the same count as
// the twin with a local. The loop makes a per-iteration leak visible.
//
// MEASURED: 200 iterations of this program leaked 7253 bytes in 398
// allocations under LeakSanitizer before the literal's references were given
// back (one reference per slot, per iteration) — the round-1 tip of this
// lane. The literal's own references are the STRING slots it builds, and
// `lowerReturnCollectionLiteral` does not give them back (the literal is not
// a value that leaves `lowerExpr`); the call-argument and property-set paths
// call `inlineArrayLiteralLeaving` for exactly this, and so does the join's
// right arm now.
//
// This row runs under runAotChecked (the ASan/LSan memory net): a value row
// cannot see a leak. `runAotChecked` reports a sanitizer fire as `ran ==
// false`, so `r.ran` IS the leak assertion here — a program that leaks one
// reference per slot per iteration fails this row.
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           literal_right_operand_releases_its_references_spec_37_8) {
    auto r = runAotChecked(
        "module M; "
        "import System; "
        "public class H "
        "  public F: [2]string := [\"h\", \"ii\"]; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var n in 0..199 do "
        "      var i: H? := null; "
        "      var q := i?.F ?? [\"l\" + n.ToString(), \"m\"]; "
        "      t += q[0].Length; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "690\n");
}

// §37.8 / §37.6 K8.1: the same for a CLASS-typed element (a borrow): the
// literal's slots hold no reference of their own, and the join's value takes
// none either — so the loop leaks nothing.
//
// MEASURED: 0 bytes in 0 allocations on this fix's tip, and 0 on the base as
// well (the base does not lower the join at all — the assignment is dropped,
// #2961 — so there is nothing to leak). The row pins the VALUE: the class
// element's own field is read through the borrow (§15.1).
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           literal_class_element_releases_its_references_spec_37_8) {
    auto r = runAotChecked(
        "module M; "
        "import System; "
        "public class Item "
        "  public N: int := 0; "
        "  public constructor(n: int) N := n; end constructor; "
        "end Item; "
        "public class HC "
        "  public C: [2]Item; "
        "  public constructor(a: Item, b: Item) C := [a, b]; end constructor; "
        "end HC; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var n in 0..199 do "
        "      using var x := new Item(n); "
        "      using var y := new Item(n + 1); "
        "      var i: HC? := null; "
        "      var q := i?.C ?? [x, y]; "
        "      t += q[1].N; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "20100\n");
}

// §5.1 / §15.1: the same INLINE-ARRAY TARGET arm, reached from a LOCAL
// DECLARATION rather than from the join's right operand. §5.1's conversion
// list has no row that reaches an inline array (a VALUE type, §8.7, that
// implements no interface), so a `string` initializer is REFUSED — the same
// way `var x: int := "zz";` is.
//
// This is the WHOLE FAMILY the sema's check now reaches (the review's
// finding: "§7.7's assignability check must reach an inline-array target"),
// so the reach is pinned here and not only at the `??`.
//
// MEASURED on the base (0fcafe6cc): the program COMPILED (the sema fell
// through the question unanswered) and the string was written into slot 0 of
// a `string`-typed array — a silently wrong value.
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           local_decl_string_into_an_inline_array_refused_spec_5_1) {
    auto r = runAot(
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var x: [2]string := \"zz\"; "
        "    Console.WriteLine(x[0]); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(!r.ran);
}

// §15.1: "[3]int and [4]int are distinct types that do not interconvert" —
// the EXTENT is part of the type, so a `[3]string` local is not convertible
// to a `[2]string` local.
//
// MEASURED on the base (0fcafe6cc): the program COMPILED, and the three
// slots were copied into a two-slot array.
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           local_decl_other_extent_into_an_inline_array_refused_spec_15_1) {
    auto r = runAot(
        "module M; "
        "import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var y: [3]string := [\"a\", \"b\", \"c\"]; "
        "    var x: [2]string := y; "
        "    Console.WriteLine(x[0]); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(!r.ran);
}

// §37.8 / §37.6 K8.1: the RECORD-typed element. The literal's own references
// are the RECORDS' strings, and they are given back by the aggregate's own
// scope-end release (the component plan of #9543) — the same release a
// DECLARED array's slots get. So the loop leaks nothing, exactly like the
// twin with a LOCAL (`var r: [2]Rec := [...]; var q := i?.F ?? r;`, which
// leaks 0 bytes in 0 allocations).
//
// MEASURED (LeakSanitizer, 200 iterations): this program leaked 14780 bytes in
// 800 allocations before the aggregate's own references were given back — one
// record per slot, per iteration, the records' own strings. It leaks 0 now.
//
// The row runs under runAotChecked (the ASan/LSan memory net): `runAotChecked`
// reports a sanitizer fire as `ran == false`, so `r.ran` IS the leak
// assertion.
BEZEL_TEST(codegen_inline_array_coalesce_index_11432,
           literal_record_element_releases_its_references_spec_37_8) {
    auto r = runAotChecked(
        "module M; "
        "import System; "
        "public record Rec(S: string); "
        "public class H "
        "  public F: [2]Rec := [new Rec(\"x\"), new Rec(\"yy\")]; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var n in 0..199 do "
        "      var i: H? := null; "
        "      var q := i?.F ?? [new Rec($\"r{n}\"), new Rec($\"rr{n}\")]; "
        "      t += q[1].S.Length; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "890\n");
}
