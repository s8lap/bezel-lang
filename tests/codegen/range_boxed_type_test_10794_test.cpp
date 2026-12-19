// Regression tests for issue #10794 — a BOXED `Range<T>` must test and cast
// as its own type.
//
// Language spec §8.6 (*Boxing*, v0.363): "When a value type is used where
// `Object` (or an interface implemented by the value type) is expected, the
// value is boxed: a heap-allocated wrapper holds the value." §12.7 (*Type
// tests*, v0.363): "`is T` tests whether a value is an instance of `T` and
// produces `bool`" and "*Narrowing at an `Object` or interface location* …
// that carrier's storage is a §8.6 box". §17.4 (*`as` on value types*,
// v0.363): "When the target type is a value type, `x as T` produces `T?`: the
// boxed `Object`-or-interface input is unboxed to the value type if
// compatible, and the result is `null` otherwise." stdlib §9.8 (v0.363):
// "`Range<T>` is a compiler-intrinsic record" — a VALUE type, hence boxable
// under §8.6's general rule.
//
// MEASURED BEFORE THE FIX (base r30-c1 = 9699f779e), single module:
//
//   var o: Object := 1..4;
//   Console.WriteLine(o is Range<int>);   → "False"   (must be "True")
//
// and the cast arm emitted MALFORMED IR:
//
//   if o as Range<int> <> null then … end;
//   → "Both operands to ICmp instruction are not of the same type!
//      %has.val = icmp ne i64 %has.val8, i8 0
//      bezelc: codegen error: IR verification failed"
//
// THE ROOT CAUSE (two halves, one defect): the type-test / type-pattern
// target of a boxable VALUE type must be the descriptor the BOX carries at
// vtable[0] — the tag emitIsA compares against. For a record/enum/choice
// that descriptor IS the type's `descArray_` entry; for the compiler-
// intrinsic `Range<T>` it is a DIFFERENT global, the per-T
// `btd$rngbox$<T>` (ensureRangeBoxVtable), while `descArray_` holds the
// Range CLASS's own `td$Range`. The lookup therefore resolved the CLASS
// descriptor, the box's chain never contained it, and the test answered
// FALSE — SILENTLY, with no #2775 "dropped" warning, because a descriptor
// DID resolve. The `as` half is the same miss read the other way: the
// unbox arm produced the BARE Range struct where every consumer reads the
// tagged {hasValue, payload} carrier of `Range<int>?`, so the `<> null`
// comparison extracted the Range's first i64 word as the hasValue tag.
//
// The fix moves the Range's box-descriptor arm in `boxDescriptorFor` ahead
// of the `Named && declaration` arm (which early-returns), routes the
// type-PATTERN target through the same resolver, and admits the Range into
// the tagged-carrier arm of the `as` unbox.
//
// The rows here are the ones that are RED on the base. The shapes that are
// already correct on the base (a null carrier, a non-Range carrier, a
// `Range<long>` target over a boxed `Range<int>`) are in the lane's
// `corpus-candidates/` directory, not here — a gtest row that is green on
// the base pins nothing.

#include "support/aot_support.hpp"  // runAot, runAotChecked
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

std::string prog(const std::string& mainBody, const std::string& decls = "") {
    return "module M;\n" + decls +
           "class C\n  public static method Main(): int\n" + mainBody +
           "  end Main;\nend C;\n";
}

// stdout of a program that must compile, run and exit 0. A row that did not
// run reads as a marker no expectation equals.
std::string out(const std::string& mainBody, const std::string& decls = "") {
    auto r = runAot(prog(mainBody, decls));
    if (!r.ran) return "<did not run>";
    if (r.exitCode != 0) return "<exit " + std::to_string(r.exitCode) + ">";
    return r.stdoutText;
}

}  // namespace

// ── The issue's own repro: the `is` test over a boxed Range ───────────────

// §12.7: "`is T` tests whether a value is an instance of `T`". A boxed
// `Range<int>` IS a `Range<int>` (§8.6's box holds the value; §8.2: a
// value's runtime type is its static type). Base: printed "False".
BEZEL_TEST(range_boxed_type_test_10794,
           boxed_range_tests_as_its_own_type_spec_8_6_spec_12_7) {
    BEZEL_EXPECT_EQ(std::string("True\n"),
                    out("    var o: Object := 1..4;\n"
                        "    Console.WriteLine(o is Range<int>);\n"
                        "    return 0;\n"));
}

// The `is not` twin — §12.7: "`is not T` … is its negation".
BEZEL_TEST(range_boxed_type_test_10794,
           boxed_range_fails_the_negated_test_spec_12_7) {
    BEZEL_EXPECT_EQ(std::string("False\n"),
                    out("    var o: Object := 1..4;\n"
                        "    Console.WriteLine(o is not Range<int>);\n"
                        "    return 0;\n"));
}

// ── The issue's second arm: the `as` cast ─────────────────────────────────

// §17.4: "`x as T` produces `T?`: the boxed `Object`-or-interface input is
// unboxed to the value type if compatible, and the result is `null`
// otherwise." The base emitted malformed IR here ("Both operands to ICmp
// instruction are not of the same type!"), so the program did not compile at
// all and the row was red for that reason.
BEZEL_TEST(range_boxed_type_test_10794,
           boxed_range_casts_to_a_nullable_range_spec_17_4) {
    BEZEL_EXPECT_EQ(std::string("True\n"),
                    out("    var o: Object := 1..4;\n"
                        "    var r := o as Range<int>;\n"
                        "    Console.WriteLine(r <> null);\n"
                        "    return 0;\n"));
}

// The issue's own spelling — the null-forgiving operator on the cast. §17.8
// (`!`) over the `Range<int>?` the cast produces.
BEZEL_TEST(range_boxed_type_test_10794,
           boxed_range_cast_unwrapped_by_the_null_forgiving_operator_spec_17_4) {
    BEZEL_EXPECT_EQ(std::string("Range(Start: 1, End: 4, Step: 1, "
                                 "IsEndInclusive: True, IsOpenEnded: False, "
                                 "IsEmpty: False)\n"),
                    out("    var o: Object := 1..4;\n"
                        "    Console.WriteLine((o as Range<int>)!.ToString());\n"
                        "    return 0;\n"));
}

// The cast's RESULT is the unboxed VALUE (stdlib §9.8's six-property
// rendering), not the box: §17.4's "unboxed to the value type".
BEZEL_TEST(range_boxed_type_test_10794,
           cast_yields_the_unboxed_value_spec_17_4_stdlib_9_8) {
    BEZEL_EXPECT_EQ(std::string("Range(Start: 2, End: 9, Step: 3, "
                                 "IsEndInclusive: False, IsOpenEnded: False, "
                                 "IsEmpty: False)\n"),
                    out("    var o: Object := 2..<9 step 3;\n"
                        "    var r := o as Range<int>;\n"
                        "    if r <> null then\n"
                        "      Console.WriteLine(r!.ToString());\n"
                        "    end;\n"
                        "    return 0;\n"));
}

// ── The type PATTERN (§19.3) ──────────────────────────────────────────────

// §19.3 (*Type patterns with binding*): "`var n: int`, `var d: Dog`" — the
// pattern's test is the type test, so a boxed `Range<int>` matches a
// `var r: Range<int>` arm. Base: the arm never matched (the pattern target
// resolved the Range CLASS's descriptor, not the box's).
BEZEL_TEST(range_boxed_type_test_10794,
           boxed_range_matches_a_typed_pattern_spec_19_3) {
    BEZEL_EXPECT_EQ(std::string("range:Range(Start: 1, End: 4, Step: 1, "
                                 "IsEndInclusive: True, IsOpenEnded: False, "
                                 "IsEmpty: False)\n"),
                    out("    var o: Object := 1..4;\n"
                        "    var hit := \"\";\n"
                        "    case o of\n"
                        "      var r: Range<int> => hit := \"range:\" + "
                        "r.ToString(),\n"
                        "      _ => hit := \"other\"\n"
                        "    end;\n"
                        "    Console.WriteLine(hit);\n"
                        "    return 0;\n"));
}

// ── The other instantiation (§9.8 / §14.1): `Range<long>` is a different
//    type, and its own box has its own tag ────────────────────────────────

// §14.1 (generic arity / type arguments): `Range<int>` and `Range<long>` are
// two types. The base resolved BOTH against the same Range CLASS descriptor,
// so the per-T distinction could not be seen at all.
BEZEL_TEST(range_boxed_type_test_10794,
           boxed_long_range_tests_as_range_long_spec_14_1_spec_9_8) {
    BEZEL_EXPECT_EQ(std::string("True\n"),
                    out("    var o: Object := 1L..4L;\n"
                        "    Console.WriteLine(o is Range<long>);\n"
                        "    return 0;\n"));
}

// A `Range<long>` cast — §17.4's unbox, at the second instantiation.
BEZEL_TEST(range_boxed_type_test_10794,
           boxed_long_range_casts_to_range_long_spec_17_4) {
    BEZEL_EXPECT_EQ(std::string("True\n"),
                    out("    var o: Object := 1L..4L;\n"
                        "    var r := o as Range<long>;\n"
                        "    Console.WriteLine(r <> null);\n"
                        "    return 0;\n"));
}

// ── A THIRD instantiation: `Range<char>` ──────────────────────────────────
//
// stdlib §9.8 (v0.363): "`Range<T>` is a compiler-intrinsic record" over the
// element types; `char` is one of the nine admitted ones. §14.1: the
// instantiations are distinct TYPES, so `Range<char>` has its OWN box tag.
//
// MEASURED on the base r30-c1: this row printed "False" for the `Range<char>`
// target — the base resolved the Range CLASS's descriptor for EVERY target, so
// no boxed Range ever matched. It is therefore RED on the base and PINS the
// fix (the non-author review's F5: it was mis-filed as a base-green "control"
// in the lane's corpus-candidates directory, which would have let a wrong
// fix keep it green).
BEZEL_TEST(range_boxed_type_test_10794,
           boxed_char_range_tests_as_range_char_spec_14_1_spec_9_8) {
    BEZEL_EXPECT_EQ(std::string("True\nFalse\n"),
                    out("    var o: Object := 'a'..'e';\n"
                        "    Console.WriteLine(o is Range<char>);\n"
                        "    Console.WriteLine(o is Range<int>);\n"
                        "    return 0;\n"));
}

// ── Across a module boundary (the issue's reported context) ──────────────

// The issue's reported context: a `Range<int>` passed at an `Object` formal —
// the CALLEE decides the test and the cast, in its own module. §2.8.3 rule 4
// wants ONE runtime identity per type program-wide, so the callee's
// descriptor for `Range<int>` must be the SAME global the caller's box
// carries — otherwise the callee's is-a walk finds no match and the test
// answers FALSE.
BEZEL_TEST(range_boxed_type_test_10794,
           boxed_range_tests_and_casts_inside_an_imported_member_spec_8_6) {
    const char kLib[] =
        "module Lib; "
        "public class Probe "
        "  public static method IsRange(o: Object): bool "
        "    return o is Range<int>; "
        "  end IsRange; "
        "  public static method AsRange(o: Object): bool "
        "    var r := o as Range<int>; "
        "    return r <> null; "
        "  end AsRange; "
        "end Probe;";
    std::string app =
        "module App; import Lib; "
        "public class Program "
        "  public static method Main(): int "
        "    var o: Object := 1..4; "
        "    Console.WriteLine(Lib.Probe.IsRange(o)); "
        "    Console.WriteLine(Lib.Probe.AsRange(o)); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = bezel::test::runAotModules(
        {bezel::test::ModuleSource{"Lib", kLib},
         bezel::test::ModuleSource{"App", app}},
        "App");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(0, r.exitCode);
    BEZEL_EXPECT_EQ(std::string("True\nTrue\n"), r.stdoutText);
}

// ── The `for` over a cast Range (the compiler SIGSEGV) ────────────────────
//
// §21.4: "`for` iterates any iterable source. This includes … `Range<T>`
// values (which the compiler may optimize into counted loops)" and "If the
// source is empty, the body does not execute." A `Range` of `1..4` has FOUR
// elements, so the loop runs four times.
//
// §17.4: "The result type of `as` is always nullable" — so `o as Range<int>`
// is a `Range<int>?`, whose lowered value is the TAGGED {hasValue, payload}
// carrier (§7.2), not the bare {i64,i64,i64,i8} Range struct. The `for`
// lowering read {0},{1},{2},{3} out of the BARE struct, so on the carrier
// index 2 was out of range for a two-element struct and
// `llvm::ExtractValueInst::Create` SEGFAULTED the compiler (exit 139) on
// BOTH spellings below — programs that COMPILED before #10794's carrier
// change (where they compiled to the WRONG answer, `n=0`, because the cast
// produced a zero struct). The rows are therefore RED on #10794's first
// commit: the compiler crashed instead of running.

// The INLINE spelling — the cast is the `for` source itself.
BEZEL_TEST(range_boxed_type_test_10794,
           for_over_an_inline_cast_range_spec_17_4_spec_21_4) {
    BEZEL_EXPECT_EQ(std::string("4\n"),
                    out("    var o: Object := 1..4;\n"
                        "    var n: int := 0;\n"
                        "    for var x in (o as Range<int>) do n := n + 1; end;\n"
                        "    Console.WriteLine(n);\n"
                        "    return 0;\n"));
}

// The LOCAL spelling — the cast's result bound to a `Range<int>?` local and
// then iterated.
BEZEL_TEST(range_boxed_type_test_10794,
           for_over_a_cast_range_local_spec_17_4_spec_21_4) {
    BEZEL_EXPECT_EQ(std::string("4\n"),
                    out("    var o: Object := 1..4;\n"
                        "    var r := o as Range<int>;\n"
                        "    var n: int := 0;\n"
                        "    for var x in r do n := n + 1; end;\n"
                        "    Console.WriteLine(n);\n"
                        "    return 0;\n"));
}

// The `is`-NARROWED spelling: §12.7's narrowing puts the boxed Range's
// VALUE (the bare struct) in the branch, so the loop sees the Range's own
// bounds. This row pins the §12.7 fix's own behaviour flip — the base
// answered `n=0` because the `is` test itself was broken (the box
// descriptor was unreachable), so the body never ran.
BEZEL_TEST(range_boxed_type_test_10794,
           for_over_a_narrowed_boxed_range_spec_12_7_spec_21_4) {
    BEZEL_EXPECT_EQ(std::string("4\n"),
                    out("    var o: Object := 1..4;\n"
                        "    var n: int := 0;\n"
                        "    if o is Range<int> then\n"
                        "      for var x in o do n := n + 1; end;\n"
                        "    end;\n"
                        "    Console.WriteLine(n);\n"
                        "    return 0;\n"));
}

// The explicitly-nullable local — the SAME carrier, reached without a cast.
// On the base this SEGFAULTED the compiler too (the `for` lowering had never
// handled a nullable Range source at all), so the row is red on the base for
// the same reason.
BEZEL_TEST(range_boxed_type_test_10794,
           for_over_a_nullable_range_local_spec_21_4) {
    BEZEL_EXPECT_EQ(std::string("4\n"),
                    out("    var r: Range<int>? := 1..4;\n"
                        "    var n: int := 0;\n"
                        "    for var x in r do n := n + 1; end;\n"
                        "    Console.WriteLine(n);\n"
                        "    return 0;\n"));
}

// A NULL carrier is a null Range where the loop needs the range's value:
// §17.8 (`!` "asserts non-nullness … If `x` is null at runtime,
// `NullReferenceException` is raised") and §31.4 ("NullReferenceException —
// null encountered where non-null required"). The `for` over a nullable
// Range source reads the carrier's value, so it raises exactly as
// `(o as Range<int>)!` does.
BEZEL_TEST(range_boxed_type_test_10794,
           for_over_a_null_range_raises_spec_17_8_spec_31_4) {
    BEZEL_EXPECT_EQ(std::string("raised\n"),
                    out("    var o: Object := \"not a range\";\n"
                        "    var r := o as Range<int>;\n"
                        "    try\n"
                        "      for var x in r do Console.WriteLine(x); end;\n"
                        "      Console.WriteLine(\"no raise\");\n"
                        "    catch NullReferenceException =>\n"
                        "      Console.WriteLine(\"raised\");\n"
                        "    end;\n"
                        "    return 0;\n"));
}

// ── The NARROWED receivers (the same carrier, at the member / method sites)
// ──────────────────────────────────────────────────────────────────────────
//
// §7.4: "Member access, method calls, and indexing on a nullable value are
// compile errors unless the compiler has narrowed it to non-null" — so
// `if r <> null then r.Start … end` is the ADMITTED spelling of a member
// read over the cast's `Range<int>?`. §22.6: "a read of a binding §7.4 has
// narrowed non-null is of its non-nullable type" — so the read denotes the
// Range's VALUE.
//
// The narrowed read still LOADS the carrier the local holds; codegen extracts
// the payload of a §7.4-narrowed read at ONE central place (the #6674
// unwrap), and the sema PUBLISHES the read so that unwrap fires. The Range
// was missing from the published families (the date/time value builtins and
// the span views), so the carrier reached every Range consumer — the member
// reads, `Contains`, `ToString`, the LINQ receiver path — and each read the
// carrier's fields as the Range's four. The carrier's field 2 is out of
// range for a two-element struct, so `llvm::ExtractValueInst::Create`
// SEGFAULTED the compiler (exit 139).
//
// These rows are RED on #10794's first commit (the compiler crashed) and
// RED on the base (the base's `as` emitted MALFORMED IR for the `<> null`
// test, so the program did not compile at all).

// The member reads — §16.3 / stdlib §9.8's six declared properties.
BEZEL_TEST(range_boxed_type_test_10794,
           narrowed_cast_range_member_reads_spec_16_3_spec_7_4) {
    BEZEL_EXPECT_EQ(std::string("1\n4\n1\nTrue\nFalse\nFalse\n"),
                    out("    var o: Object := 1..4;\n"
                        "    var r := o as Range<int>;\n"
                        "    if r <> null then\n"
                        "      Console.WriteLine(r.Start ?? -1);\n"
                        "      Console.WriteLine(r.End ?? -1);\n"
                        "      Console.WriteLine(r.Step);\n"
                        "      Console.WriteLine(r.IsEndInclusive);\n"
                        "      Console.WriteLine(r.IsOpenEnded);\n"
                        "      Console.WriteLine(r.IsEmpty);\n"
                        "    end;\n"
                        "    return 0;\n"));
}

// `Contains` — §16.3: "`Contains(v)` is `true` iff the range is nonempty
// under iteration and `v` lies within the endpoint extent".
BEZEL_TEST(range_boxed_type_test_10794,
           narrowed_cast_range_contains_spec_16_3_spec_7_4) {
    BEZEL_EXPECT_EQ(std::string("True\nFalse\n"),
                    out("    var o: Object := 1..4;\n"
                        "    var r := o as Range<int>;\n"
                        "    if r <> null then\n"
                        "      Console.WriteLine(r.Contains(3));\n"
                        "      Console.WriteLine(r.Contains(9));\n"
                        "    end;\n"
                        "    return 0;\n"));
}

// `ToString` — §8.5: the auto-property surface the generated member renders.
BEZEL_TEST(range_boxed_type_test_10794,
           narrowed_cast_range_to_string_spec_8_5_spec_7_4) {
    BEZEL_EXPECT_EQ(std::string("Range(Start: 1, End: 4, Step: 1, "
                                 "IsEndInclusive: True, IsOpenEnded: False, "
                                 "IsEmpty: False)\n"),
                    out("    var o: Object := 1..4;\n"
                        "    var r := o as Range<int>;\n"
                        "    if r <> null then\n"
                        "      Console.WriteLine(r.ToString());\n"
                        "    end;\n"
                        "    return 0;\n"));
}

// The LINQ receiver path — §29: `Range<T>` implements `IEnumerable<T>`, so
// the receiver-position operators enumerate it.
BEZEL_TEST(range_boxed_type_test_10794,
           narrowed_cast_range_linq_receiver_spec_29_spec_7_4) {
    BEZEL_EXPECT_EQ(std::string("4\n20\n"),
                    out("    var o: Object := 1..4;\n"
                        "    var r := o as Range<int>;\n"
                        "    if r <> null then\n"
                        "      Console.WriteLine(r.Count());\n"
                        "      Console.WriteLine(r.Select(lambda(x) => x * 2).Sum());\n"
                        "    end;\n"
                        "    return 0;\n"));
}

// The EXPLICITLY nullable local — the same carrier, reached without a cast.
// The member read over it SEGFAULTED the compiler on the base too (the
// `for` lowering had never handled a nullable Range source, and neither had
// the member read), so this row pins a REPAIR of a pre-existing defect that
// the carrier work reaches.
BEZEL_TEST(range_boxed_type_test_10794,
           narrowed_nullable_range_member_reads_spec_16_3_spec_7_4) {
    BEZEL_EXPECT_EQ(std::string("1\n4\nTrue\n"),
                    out("    var r: Range<int>? := 1..4;\n"
                        "    if r <> null then\n"
                        "      Console.WriteLine(r.Start ?? -1);\n"
                        "      Console.WriteLine(r.End ?? -1);\n"
                        "      Console.WriteLine(r.Contains(3));\n"
                        "    end;\n"
                        "    return 0;\n"));
}

// ── The sanitized leg ─────────────────────────────────────────────────────

// The `as` arm RELEASES the operand's box (§28.9: boxed values are runtime-
// managed), and the unbox reads the payload out of it. Looped, so a
// per-iteration leak of the box is not a one-shot the leak oracle could
// miss. The sum makes every iteration's answer observable.
BEZEL_TEST(range_boxed_type_test_10794,
           boxed_range_cast_is_clean_under_asan_spec_8_6_spec_28_9) {
    auto r = runAotChecked(prog(
        "    var n: int := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var o: Object := 1..4;\n"
        "      if o is Range<int> then n := n + 1; end;\n"
        "      var r := o as Range<int>;\n"
        "      if r <> null then n := n + 1; end;\n"
        "    end;\n"
        "    Console.WriteLine(n);\n"
        "    return 0;\n"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(0, r.exitCode);
    BEZEL_EXPECT_EQ(std::string("400\n"), r.stdoutText);
}
