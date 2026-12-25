// fix #11473 / §19.3 (v0.377): a `case` whose scrutinee is a USER record and
// whose arm is a record-destructuring pattern over a DIFFERENT record took
// that arm instead of falling through to the catch-all — the arm's body ran
// and the pattern's binding was read from the WRONG component of the
// scrutinee.
//
// THE FAULT. §19.3 (v0.377), *Record destructuring*, QUOTED: "The type name
// followed by parenthesized bindings MATCHES THE TYPE and binds positional
// fields by position. The number of bindings must match the record's
// positional-field count." The head's TYPE decides whether the arm applies: a
// head that names a different record than the scrutinee's does not match, and
// the dispatch falls through to the next arm.
//
// The matcher decided the arm's applicability by ARITY alone — the number of
// bindings against the head's positional count — and then read the
// scrutinee's FIRST component whatever the head named.
//
// MEASURED (issue #11473, on the base): the repro printed `[three 1]` — the
// `Three` arm ran, and its binding `a` held the scrutinee's first component
// (`Two`'s `A`, the value 1), not `Three`'s `C`. No diagnostic, exit code 0.
//
// THE FIX. The matcher compares the head's record with the SCRUTINEE's record
// — by IDENTITY: a user record by its TypeSymbol (the very declaration the
// head resolved to), a built-in record by its NAME (a built-in record has no
// TypeSymbol). On a mismatch the arm does not apply: the dispatch falls
// through to the next arm, exactly as a head that matches no value does.
//
// WHAT DOES NOT CHANGE. A REFERENCE scrutinee (an `Object` / an interface / a
// class instance) keeps the runtime is-a test — the head's record is what it
// tests for. The two INSTANTIATIONS of one generic record are the same record
// (§14.1), so a generic record's head still matches at either instantiation.
// Those shapes are the CONTROLS, and they are pinned by the conformance corpus
// rather than by a gtest row (a row that is green on the base pins nothing);
// the programs live beside this file's lane probes.

#include <string>

#include "support/aot_support.hpp"  // runAotOut — AOT test harness
#include "test_harness.hpp"

using bezel::test::runAotOut;

namespace {

// ── (a) THE ISSUE'S REPRO — a head over a DIFFERENT user record.
//
// The scrutinee is a `Two` (two positional fields) and the head names a
// `Three` (one). The arm must NOT apply: the catch-all runs and the program
// prints `[other]`.
//
// Before the fix the `Three` arm ran and printed `[three 1]` — the binding
// read the scrutinee's FIRST component (`Two`'s `A`, the value 1).
const char* kMismatchedHead =
    "module M; "
    "import System; "
    "record Two(A: int, B: string); "
    "record Three(C: int); "
    "class Program "
    "  public static method Main(): int "
    "    var p := new Two(1, \"x\"); "
    "    var r := \"\"; "
    "    case p of "
    "      Three(a) => r := $\"three {a}\" "
    "      , _ => r := \"other\" "
    "    end case; "
    "    Console.WriteLine(\"[\" + r + \"]\"); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

// ── (b) The same arity on both sides — the ARITY check cannot decide this.
//
// `Two(A, B)` and `Other(A, B)` have the SAME positional-field count, so the
// arity agrees and only the TYPE distinguishes them. The arm must still not
// apply: the catch-all runs and the program prints `[other]`.
//
// Before the fix the `Other` arm ran and printed `[other 1 x]` — the two
// bindings read the scrutinee's components.
const char* kMismatchedHeadSameArity =
    "module M; "
    "import System; "
    "record Two(A: int, B: string); "
    "record Other(A: int, B: string); "
    "class Program "
    "  public static method Main(): int "
    "    var p := new Two(1, \"x\"); "
    "    var r := \"\"; "
    "    case p of "
    "      Other(a, b) => r := $\"other {a} {b}\" "
    "      , _ => r := \"other\" "
    "    end case; "
    "    Console.WriteLine(\"[\" + r + \"]\"); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

// ── (c) A user-record head over a BUILT-IN record's scrutinee.
//
// The scrutinee is stdlib §4.8's `DictionaryEntry<int, int>` (two components:
// `Key`, `Value`) and the head names a user record with ONE positional field.
// The two layouts do not even agree, so the arm must not apply: the catch-all
// runs and the program prints `[other]`.
//
// Before the fix the `Three` arm ran and printed `[three 3]` — the binding
// read the built-in record's first component (its `Key`, the value 3) as the
// user record's `int` field.
const char* kUserHeadOverBuiltinScrutinee =
    "module M; "
    "import System; "
    "import System.Collections.Generic; "
    "record Three(C: int); "
    "class Program "
    "  public static method Main(): int "
    "    var e := new DictionaryEntry<int, int>(3, 4); "
    "    var r := \"\"; "
    "    case e of "
    "      Three(a) => r := $\"three {a}\" "
    "      , _ => r := \"other\" "
    "    end case; "
    "    Console.WriteLine(\"[\" + r + \"]\"); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

// ── (d) A GENERIC head over a BUILT-IN scrutinee, with an `is` GUARD.
//
// The head `Pair` is generic and the scrutinee is a built-in record, so the
// head's field types are the ERASED type parameters — the case sema
// admits (a built-in record's components come from the scrutinee's
// instantiation, so the instantiation IS determined).
//
// The guard is the load-bearing part: the arm's binding slots must carry a
// type the guard's type test can be lowered AGAINST. MEASURED: with the
// erased representation (i32) the type test had no lowering, the `case`
// lowering ABORTED, and the module failed with "Basic Block in function
// 'main' does not have terminator!".
//
// The arm must not apply (the head names a different record than the
// scrutinee's), so the catch-all runs and the program prints `[other]`.
//
// Before the fix the `Pair` arm ran and printed `[is|q]` — the guard's
// binding read the built-in record's first component.
const char* kGenericHeadWithIsGuard =
    "module M; "
    "import System; "
    "import System.Collections.Generic; "
    "record Pair<K, V>(Key: K, Value: V); "
    "class Program "
    "  public static method Main(): int "
    "    var e := new DictionaryEntry<int, string>(1, \"q\"); "
    "    var r := \"\"; "
    "    case e of "
    "      Pair(a, b) when b is string => r := $\"is|{b}\" "
    "      , _ => r := \"other\" "
    "    end case; "
    "    Console.WriteLine(\"[\" + r + \"]\"); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

// ── (e) A head with MORE fields than the scrutinee has components.
//
// The head names three fields; the scrutinee has two. The two layouts do
// not agree, so the arm must not apply — and the module must COMPILE.
//
// MEASURED on the base: the compiler SEGFAULTED (exit 139). The matcher
// read the scrutinee's third component out of a two-component struct — an
// out-of-range read the backend never checked. A compiler crash on a legal
// program is the defect this row pins.
const char* kHeadWithMoreFields =
    "module M; "
    "import System; "
    "record Two(A: int, B: string); "
    "record Three(A: int, B: string, C: int); "
    "class Program "
    "  public static method Main(): int "
    "    var p := new Two(1, \"x\"); "
    "    var r := \"\"; "
    "    case p of "
    "      Three(a, b, c) => r := $\"three {a}\" "
    "      , _ => r := \"other\" "
    "    end case; "
    "    Console.WriteLine(\"[\" + r + \"]\"); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

// ── (f) A head whose field TYPES differ from the scrutinee's components.
//
// The head's `X` is a `string` and the scrutinee's first component is an
// `int` — the two layouts disagree, so the arm must not apply, and the
// module must COMPILE.
//
// MEASURED on the base: the module failed to compile ("IR verification
// failed (malformed IR emitted)"): the matcher read the scrutinee's `int`
// component into the head's `string` binding, and the arm's body
// interpolated it as a string.
const char* kHeadWithOtherFieldTypes =
    "module M; "
    "import System; "
    "record Two(A: int, B: string); "
    "record Other(X: string, Y: int); "
    "class Program "
    "  public static method Main(): int "
    "    var p := new Two(1, \"x\"); "
    "    var r := \"\"; "
    "    case p of "
    "      Other(x, y) => r := $\"other {x}\" "
    "      , _ => r := \"other\" "
    "    end case; "
    "    Console.WriteLine(\"[\" + r + \"]\"); "
    "    return 0; "
    "  end Main; "
    "end Program; ";

}  // namespace

// ---------------------------------------------------------------------------
// (a) THE REPRO. Before the fix: `[three 1]` (the wrong component, in the
// wrong arm); with the fix: `[other]`.
// ---------------------------------------------------------------------------

BEZEL_TEST(case_destructuring_mismatched_record_11473,
           mismatched_user_record_head_does_not_match_spec_19_3) {
    BEZEL_EXPECT_EQ(runAotOut(kMismatchedHead), "[other]");
}

// ---------------------------------------------------------------------------
// (b) The same arity on both sides — only the TYPE distinguishes the two
// records, so the arm must not apply.
// ---------------------------------------------------------------------------

BEZEL_TEST(case_destructuring_mismatched_record_11473,
           mismatched_user_record_head_same_arity_does_not_match_spec_19_3) {
    BEZEL_EXPECT_EQ(runAotOut(kMismatchedHeadSameArity), "[other]");
}

// ---------------------------------------------------------------------------
// (c) A user-record head over a BUILT-IN record's scrutinee — the two
// layouts do not agree, so the arm must not apply.
// ---------------------------------------------------------------------------

BEZEL_TEST(case_destructuring_mismatched_record_11473,
           user_record_head_over_builtin_scrutinee_does_not_match_spec_19_3) {
    BEZEL_EXPECT_EQ(runAotOut(kUserHeadOverBuiltinScrutinee), "[other]");
}

// ---------------------------------------------------------------------------
// (d) A GENERIC head over a built-in scrutinee, with an `is` guard — the arm
// must not apply AND the module must compile.
//
// Before the fix the `Pair` arm ran and printed `[is|q]` (the guard's
// binding read the built-in record's first component); with an intermediate
// state of this fix the module failed to compile at all ("Basic Block in
// function 'main' does not have terminator!").
// ---------------------------------------------------------------------------

BEZEL_TEST(case_destructuring_mismatched_record_11473,
           generic_head_with_is_guard_over_builtin_scrutinee_spec_19_3) {
    BEZEL_EXPECT_EQ(runAotOut(kGenericHeadWithIsGuard), "[other]");
}

// ---------------------------------------------------------------------------
// (e) A head with MORE fields than the scrutinee has components.
//
// Before the fix: the compiler SEGFAULTED (exit 139) on the out-of-range
// component read; with the fix the module compiles and the catch-all runs.
// ---------------------------------------------------------------------------

BEZEL_TEST(case_destructuring_mismatched_record_11473,
           head_with_more_fields_than_the_scrutinee_compiles_spec_19_3) {
    BEZEL_EXPECT_EQ(runAotOut(kHeadWithMoreFields), "[other]");
}

// ---------------------------------------------------------------------------
// (f) A head whose field TYPES differ from the scrutinee's components.
//
// Before the fix the module failed to compile ("IR verification failed
// (malformed IR emitted)"); with the fix it compiles and the catch-all runs.
// ---------------------------------------------------------------------------

BEZEL_TEST(case_destructuring_mismatched_record_11473,
           head_with_other_field_types_compiles_spec_19_3) {
    BEZEL_EXPECT_EQ(runAotOut(kHeadWithOtherFieldTypes), "[other]");
}
