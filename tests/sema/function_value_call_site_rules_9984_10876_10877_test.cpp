// Spec-derived regression test for issues #9984, #10876 and #10877 — a call
// through a function-typed VALUE checks its arguments.
//
// ── WHAT THE SPEC REQUIRES ───────────────────────────────────────────────
//
// §27.1 *Function types* (v0.377): "Function types may include parameter
// names. Names are documentation only; they do not affect type identity …
// Calls are positional." A function type declares no DEFAULT value (§22.5's
// defaults are a method-declaration feature; §27.1's type has no slot for
// one), so the argument COUNT must match the type's parameter count.
//
// §22.3 *Parameter modifiers* (v0.377): "`ref` — pass by reference. The
// caller writes `ref` at the call site." and "`out` — output parameter. The
// caller writes `out`." So a `ref` parameter is filled only by a `ref`
// argument, an `out`/`out owned` parameter only by an `out`-family argument
// (§22.4's inline declarations), and a plain (or `owned`) parameter only by
// an argument carrying no `ref`/`out`.
//
// §22.3 *Exact referent type* (v0.377): "The argument's static type must be
// exactly the parameter's referent type. Because the parameter aliases the
// caller's location, no §5.1 implicit conversion is admitted — not even a
// widening one that an ordinary by-value argument would take at the §22.6
// applicability check."
//
// §5.1: every OTHER argument must be assignable to its parameter, whatever
// its neighbours carry.
//
// A function VALUE's parameter modifier is part of its TYPE — §27.1
// (v0.377): "Function types may include the parameter modifiers `owned`,
// `ref`, `out`, `scoped`, and the combination `out owned`. The modifier is
// part of the type" — so all four rules hold at a call through one.
//
// ── THE GAP ─────────────────────────────────────────────────────────────
//
// The function-VALUE path checked the arity and the per-argument
// assignability ONLY while NO argument carried a modifier or a discard — one
// `ref` argument turned the whole check off (`simple = false`) — and it
// never applied §22.3's marker rule or its exact-referent rule at all.
//
// MEASURED on the base (staging 609a272f4, bezelc 0.0.0):
//
//   * `var g := lambda(ref x: int) => x; Console.WriteLine(g(1));` compiled
//     (exit 0) and printed NOTHING — the call did not lower and the
//     statement that used its result was dropped (#9984's repro).
//   * `g(ref a)` at a PLAIN parameter compiled clean and printed GARBAGE.
//   * `g(ref a)` where the parameter is `ref long` and the argument an
//     `int` compiled clean and read eight bytes out of the caller's
//     four-byte slot.
//   * `var g := lambda(ref x: int, y: int) => x + y; g(ref a, "str");`
//     compiled clean and printed a garbage number (#10876).
//   * `g(ref a)` at `(ref int, int) -> int` compiled clean and the
//     statement emitted nothing (#10876's arity rows).
//   * `static method Run<T>(f: (ref T) -> T, v: T): T` with `f(ref i)`
//     over an `int` compiled clean and SEGFAULTED (#10877).
//
// The METHOD form enforces every one of these rules (`resolveOverload`'s
// §22.3/§22.6 marker filter, `checkArgsAgainstParams`' §22.3 exact-referent
// check, `checkArgsAgainstParams`' §5.1 per-argument check), so the
// function-VALUE path now answers the same.
//
// ── WHAT EACH ROW PINS ───────────────────────────────────────────────────
//
// Every row below is RED on the base (the program compiles there, and runs
// or prints the wrong thing) and GREEN with the fix. Each asserts the
// SPECIFIC diagnostic — not `hasErrors()` alone — so the row pins the RULE,
// not merely a rejection.
//
// The ADMITTING TWINS (the same shapes with a legal call-site marker and an
// exactly matching referent type) are in this lane's `corpus-candidates/`
// directory rather than as gtest rows: they are green on the base AND on the
// tip, so as gtest rows they would pin nothing (lane contract §7).
//
// #10877's own shape — a `ref` argument at a parameter whose type is an
// in-scope TYPE PARAMETER — is the row that says the referent type is
// compared as a type of its own: inside the generic body `T` is a fixed type
// distinct from `int`, so `f(ref i)` over `f: (ref T) -> T` does not match.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The §22.3 call-site MARKER rule: "has a call-site `ref`/`out` mismatch".
bool rejectsWithMarkerMismatch(const std::string& program) {
    auto r = runAot(program);
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity == bezel::Severity::Error &&
            d.message.find("has a call-site `ref`/`out` mismatch") !=
                std::string::npos &&
            d.message.find("\xC2\xA7""22.3") != std::string::npos)
            return true;
    }
    return false;
}

// §22.3 *Exact referent type*: "does not match the parameter's referent
// type".
bool rejectsWithReferentMismatch(const std::string& program) {
    auto r = runAot(program);
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity == bezel::Severity::Error &&
            d.message.find("does not match the parameter's referent type") !=
                std::string::npos &&
            d.message.find("\xC2\xA7""22.3") != std::string::npos)
            return true;
    }
    return false;
}

// §27.1's arity answer for a call through a function value.
bool rejectsWithFunctionValueArity(const std::string& program) {
    auto r = runAot(program);
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity == bezel::Severity::Error &&
            d.message.find("but the function value expects") !=
                std::string::npos &&
            d.message.find("\xC2\xA7""27.1") != std::string::npos)
            return true;
    }
    return false;
}

// §5.1's assignability answer for an ordinary argument.
bool rejectsWithNotAssignable(const std::string& program) {
    auto r = runAot(program);
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity == bezel::Severity::Error &&
            d.message.find("not implicitly convertible to the target type") !=
                std::string::npos &&
            d.message.find("\xC2\xA7""5.1") != std::string::npos)
            return true;
    }
    return false;
}

}  // namespace
// ── §22.3: the call-site MARKER rule at a function-value call ───────────

// #9984's literal repro: a `ref` parameter filled by an argument that does
// NOT write `ref` at the call site. Base: compiles, and the statement that
// used the call's result is dropped (the program prints nothing).
BEZEL_TEST(function_value_call_site_rules_9984_10876_10877,
           a_missing_ref_marker_at_a_function_value_call_is_rejected_spec_22_3) {
    BEZEL_EXPECT_TRUE(rejectsWithMarkerMismatch(
        "module M; "
        "class C "
        "  public static method Main(): int "
        "    var g := lambda(ref x: int) => x; "
        "    Console.WriteLine(g(1)); "
        "    return 0; "
        "  end Main; "
        "end C; "));
}

// The other direction: a `ref` argument at a PLAIN parameter. Base: compiles
// and prints garbage.
BEZEL_TEST(function_value_call_site_rules_9984_10876_10877,
           a_superfluous_ref_marker_at_a_plain_parameter_is_rejected_spec_22_3) {
    BEZEL_EXPECT_TRUE(rejectsWithMarkerMismatch(
        "module M; "
        "class C "
        "  public static method Main(): int "
        "    var g := lambda(x: int) => x; "
        "    var a := 7; "
        "    Console.WriteLine(g(ref a)); "
        "    return 0; "
        "  end Main; "
        "end C; "));
}

// A `ref` argument at an `out` parameter — the two markers are not
// interchangeable (§22.3).
BEZEL_TEST(function_value_call_site_rules_9984_10876_10877,
           a_ref_marker_at_an_out_parameter_is_rejected_spec_22_3) {
    BEZEL_EXPECT_TRUE(rejectsWithMarkerMismatch(
        "module M; "
        "class C "
        "  public static method Main(): int "
        "    var g := lambda(out x: int) => do x := 42; end; "
        "    var a := 0; "
        "    Console.WriteLine(g(ref a)); "
        "    return 0; "
        "  end Main; "
        "end C; "));
}

// An `out` argument at a `ref` parameter.
BEZEL_TEST(function_value_call_site_rules_9984_10876_10877,
           an_out_marker_at_a_ref_parameter_is_rejected_spec_22_3) {
    BEZEL_EXPECT_TRUE(rejectsWithMarkerMismatch(
        "module M; "
        "class C "
        "  public static method Main(): int "
        "    var g := lambda(ref x: int) => x; "
        "    var a := 7; "
        "    Console.WriteLine(g(out a)); "
        "    return 0; "
        "  end Main; "
        "end C; "));
}

// ── §22.3 *Exact referent type*: the argument's static type must be
//    exactly the parameter's referent type ────────────────────────────────

// An `int` location at a `ref long` parameter — the callee would read eight
// bytes out of the caller's four-byte slot.
BEZEL_TEST(function_value_call_site_rules_9984_10876_10877,
           a_widened_referent_type_is_rejected_spec_22_3) {
    BEZEL_EXPECT_TRUE(rejectsWithReferentMismatch(
        "module M; "
        "class C "
        "  public static method Main(): int "
        "    var g := lambda(ref x: long) => x; "
        "    var a := 7; "
        "    Console.WriteLine(g(ref a)); "
        "    return 0; "
        "  end Main; "
        "end C; "));
}

// A nullable location at a non-nullable referent type: §22.3 admits no
// conversion at a `ref`/`out` position.
BEZEL_TEST(function_value_call_site_rules_9984_10876_10877,
           a_nullable_location_at_a_non_nullable_referent_is_rejected_spec_22_3) {
    BEZEL_EXPECT_TRUE(rejectsWithReferentMismatch(
        "module M; "
        "class C "
        "  public static method Main(): int "
        "    var g := lambda(ref x: int?) => x; "
        "    var a := 7; "
        "    var r := g(ref a); "
        "    if r <> null then Console.WriteLine(r); end; "
        "    return 0; "
        "  end Main; "
        "end C; "));
}

// #10877: a `ref` argument at a parameter whose type is an in-scope TYPE
// PARAMETER. Inside the generic body `T` is a type of its own, and `int` is
// not exactly `T` (§22.3). Base: compiles and SEGFAULTS (the callee is a
// `ref string` lambda over a four-byte slot).
BEZEL_TEST(function_value_call_site_rules_9984_10876_10877,
           a_ref_argument_at_a_type_parameter_is_rejected_spec_22_3) {
    BEZEL_EXPECT_TRUE(rejectsWithReferentMismatch(
        "module M; "
        "class C "
        "  static method Run<T>(f: (ref T) -> T, v: T): T "
        "    var i: int := 7; "
        "    return f(ref i); "
        "  end Run; "
        "  public static method Main(): int "
        "    Console.WriteLine(Run<string>(lambda(ref x: string) => x, \"a\")); "
        "    return 0; "
        "  end Main; "
        "end C; "));
}

// #10877's class-level twin: the type parameter is the enclosing CLASS's
// own, so it is in scope in the class's body just the same.
BEZEL_TEST(function_value_call_site_rules_9984_10876_10877,
           a_ref_argument_at_a_class_type_parameter_is_rejected_spec_22_3) {
    BEZEL_EXPECT_TRUE(rejectsWithReferentMismatch(
        "module M; "
        "class B<T> "
        "  static method Go(f: (ref T) -> int): int "
        "    var i: int := 7; "
        "    return f(ref i); "
        "  end Go; "
        "end B; "
        "class C "
        "  public static method Main(): int "
        "    Console.WriteLine(B<string>.Go(lambda(ref x: string) => 1)); "
        "    return 0; "
        "  end Main; "
        "end C; "));
}

// ── §27.1: the arity of a call through a function value ──────────────────

// #10876's arity row: too few arguments, with a `ref` argument among them.
// Base: compiles and the statement emits nothing.
BEZEL_TEST(function_value_call_site_rules_9984_10876_10877,
           too_few_arguments_beside_a_ref_argument_is_rejected_spec_27_1) {
    BEZEL_EXPECT_TRUE(rejectsWithFunctionValueArity(
        "module M; "
        "class C "
        "  public static method Main(): int "
        "    var g := lambda(ref x: int, y: int) => x + y; "
        "    var a := 7; "
        "    Console.WriteLine(g(ref a)); "
        "    return 0; "
        "  end Main; "
        "end C; "));
}

// #10876's other arity row: too many arguments.
BEZEL_TEST(function_value_call_site_rules_9984_10876_10877,
           too_many_arguments_beside_a_ref_argument_is_rejected_spec_27_1) {
    BEZEL_EXPECT_TRUE(rejectsWithFunctionValueArity(
        "module M; "
        "class C "
        "  public static method Main(): int "
        "    var g := lambda(ref x: int) => x; "
        "    var a := 7; "
        "    Console.WriteLine(g(ref a, 1)); "
        "    return 0; "
        "  end Main; "
        "end C; "));
}

// ── §5.1: the ordinary argument beside a modified one ─────────────────────

// #10876's headline row: a `string` at an `int` parameter, with a `ref`
// argument beside it. Base: compiles and prints a garbage number.
BEZEL_TEST(function_value_call_site_rules_9984_10876_10877,
           a_bad_argument_type_beside_a_ref_argument_is_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectsWithNotAssignable(
        "module M; "
        "class C "
        "  public static method Main(): int "
        "    var g := lambda(ref x: int, y: int) => x + y; "
        "    var a := 7; "
        "    Console.WriteLine(g(ref a, \"str\")); "
        "    return 0; "
        "  end Main; "
        "end C; "));
}

// A `double` at an `int` parameter, with a `ref` argument beside it.
BEZEL_TEST(function_value_call_site_rules_9984_10876_10877,
           a_widened_argument_beside_a_ref_argument_is_rejected_spec_5_1) {
    BEZEL_EXPECT_TRUE(rejectsWithNotAssignable(
        "module M; "
        "class C "
        "  public static method Main(): int "
        "    var g := lambda(ref x: int, y: int) => x + y; "
        "    var a := 7; "
        "    Console.WriteLine(g(ref a, 2.5)); "
        "    return 0; "
        "  end Main; "
        "end C; "));
}

// ── the callee FAMILIES: the rule reaches every function-typed place ────

// A function-typed PARAMETER.
BEZEL_TEST(function_value_call_site_rules_9984_10876_10877,
           a_missing_ref_marker_at_a_function_typed_parameter_is_rejected_spec_22_3) {
    BEZEL_EXPECT_TRUE(rejectsWithMarkerMismatch(
        "module M; "
        "class C "
        "  static method Apply(f: (ref int) -> int, v: int): int "
        "    return f(1); "
        "  end Apply; "
        "  public static method Main(): int "
        "    Console.WriteLine(Apply(lambda(ref x: int) => x, 7)); "
        "    return 0; "
        "  end Main; "
        "end C; "));
}

// A function-typed FIELD.
BEZEL_TEST(function_value_call_site_rules_9984_10876_10877,
           a_missing_ref_marker_at_a_function_typed_field_is_rejected_spec_22_3) {
    BEZEL_EXPECT_TRUE(rejectsWithMarkerMismatch(
        "module M; "
        "class H "
        "  public F: (ref int) -> int := lambda(ref x: int) => x; "
        "end H; "
        "class C "
        "  public static method Main(): int "
        "    using var h := new H(); "
        "    Console.WriteLine(h.F(1)); "
        "    return 0; "
        "  end Main; "
        "end C; "));
}

// A function-typed PROPERTY.
BEZEL_TEST(function_value_call_site_rules_9984_10876_10877,
           a_missing_ref_marker_at_a_function_typed_property_is_rejected_spec_22_3) {
    BEZEL_EXPECT_TRUE(rejectsWithMarkerMismatch(
        "module M; "
        "class H "
        "  private _f: (ref int) -> int := lambda(ref x: int) => x; "
        "  public property F: (ref int) -> int => _f; "
        "end H; "
        "class C "
        "  public static method Main(): int "
        "    using var h := new H(); "
        "    Console.WriteLine(h.F(1)); "
        "    return 0; "
        "  end Main; "
        "end C; "));
}

// A function-typed ARRAY ELEMENT.
BEZEL_TEST(function_value_call_site_rules_9984_10876_10877,
           a_missing_ref_marker_at_a_function_typed_element_is_rejected_spec_22_3) {
    BEZEL_EXPECT_TRUE(rejectsWithMarkerMismatch(
        "module M; "
        "class C "
        "  static method Inc(ref x: int): int => x; "
        "  public static method Main(): int "
        "    using var fs := new Array<(ref int) -> int>(); "
        "    fs.Add(Inc); "
        "    Console.WriteLine(fs[0](1)); "
        "    return 0; "
        "  end Main; "
        "end C; "));
}

// A function-typed DICTIONARY VALUE.
BEZEL_TEST(function_value_call_site_rules_9984_10876_10877,
           a_missing_ref_marker_at_a_function_typed_dictionary_value_is_rejected_spec_22_3) {
    BEZEL_EXPECT_TRUE(rejectsWithMarkerMismatch(
        "module M; "
        "class C "
        "  static method Inc(ref x: int): int => x; "
        "  public static method Main(): int "
        "    using var d := new Dictionary<string, (ref int) -> int>(); "
        "    d[\"inc\"] := Inc; "
        "    Console.WriteLine(d[\"inc\"](1)); "
        "    return 0; "
        "  end Main; "
        "end C; "));
}

// A function value RETURNED by a method.
BEZEL_TEST(function_value_call_site_rules_9984_10876_10877,
           a_missing_ref_marker_at_a_returned_function_value_is_rejected_spec_22_3) {
    BEZEL_EXPECT_TRUE(rejectsWithMarkerMismatch(
        "module M; "
        "class C "
        "  static method Inc(ref x: int): int => x; "
        "  static method Mk(): (ref int) -> int => Inc; "
        "  public static method Main(): int "
        "    Console.WriteLine(Mk()(1)); "
        "    return 0; "
        "  end Main; "
        "end C; "));
}

// A METHOD REFERENCE formed into a function-typed slot.
BEZEL_TEST(function_value_call_site_rules_9984_10876_10877,
           a_missing_ref_marker_at_a_method_reference_is_rejected_spec_22_3) {
    BEZEL_EXPECT_TRUE(rejectsWithMarkerMismatch(
        "module M; "
        "class C "
        "  static method Inc(ref x: int): int => x; "
        "  public static method Main(): int "
        "    var g: (ref int) -> int := Inc; "
        "    Console.WriteLine(g(1)); "
        "    return 0; "
        "  end Main; "
        "end C; "));
}

// A `ref` argument at a function-typed parameter of a GENERIC method, where
// the referent type is concrete.
BEZEL_TEST(function_value_call_site_rules_9984_10876_10877,
           a_missing_ref_marker_at_a_generic_function_typed_parameter_is_rejected_spec_22_3) {
    BEZEL_EXPECT_TRUE(rejectsWithMarkerMismatch(
        "module M; "
        "class C "
        "  static method Use<T>(f: (ref int) -> int, v: int): int "
        "    return f(1); "
        "  end Use; "
        "  public static method Main(): int "
        "    Console.WriteLine(Use<int>(lambda(ref x: int) => x + 1, 7)); "
        "    return 0; "
        "  end Main; "
        "end C; "));
}
