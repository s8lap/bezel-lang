// fix #9451 — the stdlib §5 LINQ operators `Concat` / `Union` / `Intersect` /
// `Except` / `Zip` did NOT check their `other` argument's TYPE against the
// declared `IEnumerable<T>` / `IEnumerable<U>` parameter (stdlib §5, v0.360;
// spec §12.9).
//
// WHAT THE DOCUMENTS REQUIRE. stdlib §5 (`System.Collections.Linq`) declares:
//     public method Concat(other: IEnumerable<T>): IEnumerable<T>;
//     public method Union(other: IEnumerable<T>): IEnumerable<T>;
//     public method Intersect(other: IEnumerable<T>): IEnumerable<T>;
//     public method Except(other: IEnumerable<T>): IEnumerable<T>;
//     public method Zip<U, R>(other: IEnumerable<U>, combine: (T, U) -> R): IEnumerable<R>;
// — the `other` parameter is an `IEnumerable` INTERFACE, so the argument must
// be a SEQUENCE whose element type fits the declared type argument:
//   * `Concat` / `Union` / `Intersect` / `Except` — `IEnumerable<T>` with T =
//     the RECEIVER's element type;
//   * `Zip` — `IEnumerable<U>` with U a METHOD type parameter INFERRED from
//     the argument, so the argument must be a sequence and its element type is
//     free.
//
// spec §12.9 (Variance) decides that fit: "`IEnumerable<T>` is covariant in T"
// (stdlib §4.12), "Variance applies only when the type argument is a reference
// type" — so a VALUE-typed element admits IDENTITY only, and the covariant
// chain runs from the ARGUMENT's element type to the PARAMETER's. stdlib §4.9
// (v0.360) is the reason an `OwningDictionary<K, V>` is in no such chain at
// all: "The interface conformance is `IDisposable` only — not
// `IOwningCollection<DictionaryEntry<K, V>>`", so it is not an
// `IEnumerable<T>` for any T.
//
// THE DEFECT (measured on the base of this branch, r30-c1 @ 09c810252): these
// five operators carry NO MethodSymbol, so the §22.5 parameter-driven argument
// check (`checkArgsAgainstParams`) never runs for them and the argument's type
// was NEVER checked. The issue's own repro compiled with rc=0 and NO
// diagnostic — only codegen's #2434 "lowerLocalDecl's initializer expression
// failed to lower to a value for this local's slot (degraded to a
// zero-initialized value)" — so the query local held a ZERO VALUE.
//
// ORACLE. The oracle is the DIAGNOSTIC (a silent acceptance is invisible in an
// exit code), so each reject row pins the exact refusal text AND that the
// rejection happened at COMPILE TIME with a real location — a crash, a hang or
// an unrelated compile error cannot pass. The two control rows assert EXACT
// stdout: the `other` argument of these operators must keep being accepted
// where it conforms.
//
// The `?.` spelling is the #8746 lane's file
// (tests/sema/spec_15_4_linq_ienumerable_literal_receiver_8746_test.cpp) —
// this file is about the ARGUMENT's TYPE, in either spelling.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// Assert the program is REJECTED at compile time with `needle` in the message.
void expectRejected(const std::string& prog, const std::string& needle) {
    JitResult r = runAot(prog);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, needle.c_str()));
}

// Assert the program COMPILES, runs to completion, and prints exactly `out`.
void expectStdout(const std::string& prog, const std::string& out) {
    JitResult r = runAot(prog);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// A `Main` over a borrowing `Array<int>` [1, 2], so each row differs only in
// the one `other` argument under test.
std::string mainWith(const std::string& locals, const std::string& stmts) {
    return "module M9451; class C public static method Main(): int "
           "var a: Array<int> := [1, 2]; " +
           locals + stmts + "return 0; end Main; end C;";
}

// The issue's own repro needs a CLASS element type: an `OwningDictionary<K, V>`
// admits a class or interface element only (stdlib §4.2 / §14.4, #1327).
std::string progWithBox(const std::string& body) {
    return "module M9451; public class Box public V: int := 1; "
           "public constructor(v: int) V := v; end constructor; end Box; "
           "public class Program public static method Main(): int " +
           body + " return 0; end Main; end Program;";
}

}  // namespace

// ===========================================================================
// THE REJECTIONS — an `other` argument that does not conform to the
// declared `IEnumerable<T>` / `IEnumerable<U>` parameter.
// ===========================================================================

// ROW 1 — the issue's literal repro. `a.Concat(od)` over an `OwningDictionary`
// whose interface conformance stdlib §4.9 gives it is
// `IDisposable` only — so it is not an `IEnumerable<T>` for any T, and the
// parameter asks for `IEnumerable<int>`.
BEZEL_TEST(stdlib_5_linq_other_arg_type_9451,
           concat_other_owning_dictionary_is_rejected) {
    expectRejected(
        progWithBox("using var od := new OwningDictionary<string, Box>(); "
                    "od[\"a\"] := new Box(1); "
                    "var a := new Array<int>(); "
                    "var q := a.Concat(od); "
                    "Console.WriteLine(q.Count()); "),
        "the argument to `Concat` has type `OwningDictionary<string, Box>`, "
        "which is not a sequence");
}

// ROW 2 — `Union(other: IEnumerable<T>)` (the `where T: hashable` block of
// stdlib §5), so the refusal must not be masked by the constraint gate.
BEZEL_TEST(stdlib_5_linq_other_arg_type_9451,
           union_other_owning_dictionary_is_rejected) {
    expectRejected(
        progWithBox("using var od := new OwningDictionary<string, Box>(); "
                    "od[\"a\"] := new Box(1); "
                    "var a := new Array<int>(); "
                    "var q := a.Union(od); "
                    "Console.WriteLine(q.Count()); "),
        "the argument to `Union` has type `OwningDictionary<string, Box>`, "
        "which is not a sequence");
}

// ROW 3 — `Intersect(other: IEnumerable<T>)`.
BEZEL_TEST(stdlib_5_linq_other_arg_type_9451,
           intersect_other_owning_dictionary_is_rejected) {
    expectRejected(
        progWithBox("using var od := new OwningDictionary<string, Box>(); "
                    "od[\"a\"] := new Box(1); "
                    "var a := new Array<int>(); "
                    "var q := a.Intersect(od); "
                    "Console.WriteLine(q.Count()); "),
        "the argument to `Intersect` has type `OwningDictionary<string, Box>`, "
        "which is not a sequence");
}

// ROW 4 — `Except(other: IEnumerable<T>)`.
BEZEL_TEST(stdlib_5_linq_other_arg_type_9451,
           except_other_owning_dictionary_is_rejected) {
    expectRejected(
        progWithBox("using var od := new OwningDictionary<string, Box>(); "
                    "od[\"a\"] := new Box(1); "
                    "var a := new Array<int>(); "
                    "var q := a.Except(od); "
                    "Console.WriteLine(q.Count()); "),
        "the argument to `Except` has type `OwningDictionary<string, Box>`, "
        "which is not a sequence");
}

// ROW 5 — `Zip<U, R>(other: IEnumerable<U>, combine: (T, U) -> R)`. The
// `other` argument is the FIRST one; the second is the combine lambda. U is
// INFERRED from the argument, so only "is a sequence" is decided here.
BEZEL_TEST(stdlib_5_linq_other_arg_type_9451,
           zip_other_owning_dictionary_is_rejected) {
    expectRejected(
        progWithBox("using var od := new OwningDictionary<string, Box>(); "
                    "od[\"a\"] := new Box(1); "
                    "var a := new Array<int>(); "
                    "var q := a.Zip(od, lambda(p: int, q: int) => p); "
                    "Console.WriteLine(q.Count()); "),
        "the argument to `Zip` has type `OwningDictionary<string, Box>`, "
        "which is not a sequence");
}

// ROW 6 — the admission is WIDER than the owning dictionary: an
// `Array<string>` at a `T = int` parameter. `IEnumerable<out T>` is covariant
// in T (stdlib §4.12), so a `string` element does not fit an `int` element
// (spec §12.9) — the argument must be a sequence of `int`.
BEZEL_TEST(stdlib_5_linq_other_arg_type_9451,
           concat_other_wrong_element_type_is_rejected) {
    expectRejected(
        mainWith("var s := new Array<string>(); s.Add(\"x\"); ",
                 "var q := a.Concat(s); Console.WriteLine(q.Count()); "),
        "the argument to `Concat` has element type `string`, but stdlib §5 "
        "declares `Concat(other: IEnumerable<int>)`");
}

// ROW 7 — the other end of the same admission: a plain `int` is not a
// sequence at all.
BEZEL_TEST(stdlib_5_linq_other_arg_type_9451,
           union_other_non_sequence_is_rejected) {
    expectRejected(
        mainWith("", "var q := a.Union(5); Console.WriteLine(q.Count()); "),
        "the argument to `Union` has type `int`, which is not a sequence");
}

// ===========================================================================
// THE CONTROLS — a conforming `other` argument stays ACCEPTED.
// ===========================================================================

// CONTROL 1 — the same element type on both sides: `IEnumerable<int>` meets
// `IEnumerable<int>`, which is identity (§12.9).
BEZEL_TEST(stdlib_5_linq_other_arg_type_9451,
           concat_other_same_element_type_is_accepted) {
    expectStdout(
        mainWith("var b := new Array<int>(); b.Add(3); b.Add(4); ",
                 "var q := a.Concat(b); Console.WriteLine(q.Count()); "),
        "4\n");
}

// CONTROL 2 — the COVARIANT chain (§12.9: "`IEnumerable<Dog>` is assignable to
// `IEnumerable<Animal>`"): the receiver's element type is `Animal` and the
// argument's is `Dog`, a subtype of it.
BEZEL_TEST(stdlib_5_linq_other_arg_type_9451,
           concat_other_covariant_element_type_is_accepted) {
    expectStdout(
        "module M9451; public class Animal public Name: string := \"a\"; "
        "end Animal; public class Dog: Animal end Dog; "
        "public class Program public static method Main(): int "
        "var a := new Array<Animal>(); using var an := new Animal(); a.Add(an); "
        "var b := new Array<Dog>(); using var dg := new Dog(); b.Add(dg); "
        "var q := a.Concat(b); Console.WriteLine(q.Count()); "
        "return 0; end Main; end Program;",
        "2\n");
}
