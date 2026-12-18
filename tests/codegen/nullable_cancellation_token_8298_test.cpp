// Regression tests for issue #8298: the None token is a PRESENT value of
// `CancellationToken?`.
//
// stdlib §6.1 (v0.363) declares `public record CancellationToken`, a VALUE
// type, with `public static readonly property None: CancellationToken`; spec
// §7.2 (v0.363): "A value type wrapped in `?` is an optional: it either holds
// a value or `null`." So `var t: CancellationToken? := CancellationToken.None;`
// holds a value: `t <> null` is True and `t!.IsCancellationRequested` is False.
// Only the `null` literal is the absent value.
//
// MEASURED on the base (r30-c1 @ 16ae8d725): the nullable token lowered to the
// bare handle pointer, and the None token's handle is the null pointer, so the
// None token read as absent at every wrap site and `t!` raised
// NullReferenceException (exit 70).
//
// Every row is RED on the base except `null_only_values_stay_absent`, the
// suite's one boundary control (see there).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;
using bezel::test::runAotOut;

namespace {

std::string prog(const std::string& body) {
    return "module M; "
           "public class P "
           "  public static method Main(): int " +
           body +
           "    return 0; "
           "  end Main; "
           "end P;";
}

}  // namespace

// The issue's repro, and the token's own behaviour, which is unchanged.
// Base: "False", then NullReferenceException (exit 70).
BEZEL_TEST(codegen_nullable_cancellation_token_8298,
           issue_8298_none_is_present_spec_7_2) {
    BEZEL_EXPECT_EQ(runAotOut(prog(
        "    var t: CancellationToken? := CancellationToken.None;\n"
        "    Console.WriteLine(t <> null);\n"
        "    Console.WriteLine(t!.IsCancellationRequested);\n"
        "    var none: CancellationToken := CancellationToken.None;\n"
        "    Console.WriteLine(none.IsCancellationRequested);\n"
        "    none.ThrowIfCancellationRequested();\n"
        "    var u: CancellationToken? := none;\n"
        "    Console.WriteLine(u <> null);\n")),
        "True\nFalse\nFalse\nTrue");
}

// A parameter, a return, a default argument and a static field. The `null`
// literal stays absent at each. Base: every None read "False".
BEZEL_TEST(codegen_nullable_cancellation_token_8298,
           none_through_parameter_return_default_and_static_field_spec_7_2) {
    BEZEL_EXPECT_EQ(runAotOut(
        "module M; "
        "public class P "
        "  public static readonly S: CancellationToken? := CancellationToken.None; "
        "  public static readonly N: CancellationToken? := null; "
        "  private static method Take(t: CancellationToken?): bool "
        "    return t <> null; "
        "  end Take; "
        "  private static method Dflt(t: CancellationToken? := CancellationToken.None): bool "
        "    return t <> null; "
        "  end Dflt; "
        "  private static method Give(): CancellationToken? "
        "    return CancellationToken.None; "
        "  end Give; "
        "  private static method GiveNull(): CancellationToken? "
        "    return null; "
        "  end GiveNull; "
        "  public static method Main(): int "
        "    Console.WriteLine(Take(CancellationToken.None));\n"
        "    Console.WriteLine(Take(null));\n"
        "    Console.WriteLine(Take(Give()));\n"
        "    Console.WriteLine(Take(GiveNull()));\n"
        "    Console.WriteLine(Dflt());\n"
        "    Console.WriteLine(S <> null);\n"
        "    Console.WriteLine(N <> null);\n"
        "    return 0; "
        "  end Main; "
        "end P;"),
        "True\nFalse\nTrue\nFalse\nTrue\nTrue\nFalse");
}

// The assignment family: `:=`, `??=` and a field store. Base: "False" for
// each, and `t!` raised.
BEZEL_TEST(codegen_nullable_cancellation_token_8298,
           none_through_assignment_is_present_spec_7_2) {
    BEZEL_EXPECT_EQ(runAotOut(
        "module M; "
        "public class Holder "
        "  public Tok: CancellationToken?; "
        "  public constructor(init: CancellationToken?) Tok := init; end constructor; "
        "end Holder; "
        "public class P "
        "  public static method Main(): int "
        "    var t: CancellationToken? := null;\n"
        "    t := CancellationToken.None;\n"
        "    Console.WriteLine(t <> null);\n"
        "    Console.WriteLine(t!.IsCancellationRequested);\n"
        "    var q: CancellationToken? := null;\n"
        "    q ??= CancellationToken.None;\n"
        "    Console.WriteLine(q <> null);\n"
        "    var h := new Holder(null);\n"
        "    h.Tok := CancellationToken.None;\n"
        "    Console.WriteLine(h.Tok <> null);\n"
        "    return 0; "
        "  end Main; "
        "end P;"),
        "True\nFalse\nTrue\nTrue");
}

// The `??` operator (§7.7) keeps a present None token and supplies the
// default for an absent one; the default here is the None token itself.
// Base: "False\nFalse".
BEZEL_TEST(codegen_nullable_cancellation_token_8298,
           none_through_coalesce_spec_7_7) {
    BEZEL_EXPECT_EQ(runAotOut(prog(
        "    var none: CancellationToken? := CancellationToken.None;\n"
        "    var abs: CancellationToken? := null;\n"
        "    var m1: CancellationToken? := none ?? CancellationToken.None;\n"
        "    Console.WriteLine(m1 <> null);\n"
        "    var m2: CancellationToken? := abs ?? CancellationToken.None;\n"
        "    Console.WriteLine(m2 <> null);\n")),
        "True\nTrue");
}

// Collection elements of type `CancellationToken?`: the array, the indexer
// store, the dictionary's `Add` and indexer, the stack and the collection
// literal. Base: every None element read "False". (`d.Add(k, None)`
// dereferenced the token handle as a boxed carrier — SIGSEGV — on an
// intermediate version of this fix.)
BEZEL_TEST(codegen_nullable_cancellation_token_8298,
           none_in_a_collection_element_is_present_spec_7_2) {
    BEZEL_EXPECT_EQ(runAotOut(prog(
        "    using var src: CancellationTokenSource := new CancellationTokenSource();\n"
        "    var arr := new Array<CancellationToken?>();\n"
        "    arr.Add(src.Token);\n"
        "    arr.Add(CancellationToken.None);\n"
        "    arr.Add(null);\n"
        "    arr[2] := CancellationToken.None;\n"
        "    Console.WriteLine($\"{arr[0] <> null} {arr[1] <> null} {arr[2] <> null}\");\n"
        "    var d := new Dictionary<string, CancellationToken?>();\n"
        "    d.Add(\"a\", CancellationToken.None);\n"
        "    d.Add(\"b\", null);\n"
        "    d[\"c\"] := CancellationToken.None;\n"
        "    Console.WriteLine($\"{d[\"a\"] <> null} {d[\"b\"] <> null} {d[\"c\"] <> null}\");\n"
        "    var s := new Stack<CancellationToken?>();\n"
        "    s.Push(null);\n"
        "    s.Push(CancellationToken.None);\n"
        "    Console.WriteLine($\"{s.Pop() <> null} {s.Pop() <> null}\");\n"
        "    var lit: Array<CancellationToken?> := [CancellationToken.None, null];\n"
        "    Console.WriteLine($\"{lit[0] <> null} {lit[1] <> null}\");\n")),
        "True True True\nTrue False True\nTrue False\nTrue False");
}

// The joins (§20, §19): an `if` expression and a `case` expression whose
// result is `CancellationToken?`. The `case` arm join used to LOAD through
// the arm's value when the result was a struct (#677's record `this` arm);
// with the token's carrier a struct, an intermediate version of this fix
// loaded through the None token's null handle (the program SIGSEGVs).
// Base: every None result read "False".
BEZEL_TEST(codegen_nullable_cancellation_token_8298,
           none_through_if_and_case_expression_is_present_spec_19_20) {
    BEZEL_EXPECT_EQ(runAotOut(prog(
        "    var c := true;\n"
        "    var x := 1;\n"
        "    var t: CancellationToken? := (if c then CancellationToken.None else null);\n"
        "    var u: CancellationToken? := (case x of 1 => CancellationToken.None, _ => null);\n"
        "    var w: CancellationToken? := (case x of 2 => CancellationToken.None, _ => null);\n"
        "    Console.WriteLine($\"{t <> null} {u <> null} {w <> null}\");\n"
        "    Console.WriteLine(u!.IsCancellationRequested);\n")),
        "True True False\nFalse");
}

// An expression-bodied getter (§23.2) whose body is the None token.
// Base: "False", then NullReferenceException.
BEZEL_TEST(codegen_nullable_cancellation_token_8298,
           none_through_getter_is_present_spec_23_2) {
    BEZEL_EXPECT_EQ(runAotOut(
        "module M; "
        "public class Provider "
        "  public property NoneToken: CancellationToken? => CancellationToken.None; "
        "end Provider; "
        "public class P "
        "  public static method Main(): int "
        "    var p := new Provider();\n"
        "    Console.WriteLine(p.NoneToken <> null);\n"
        "    Console.WriteLine(p.NoneToken!.IsCancellationRequested);\n"
        "    return 0; "
        "  end Main; "
        "end P;"),
        "True\nFalse");
}

// The carrier is a new layout (`{i8, ptr}`): under the sanitizer, over a loop,
// the None token and the `null` literal are each read from the tag and
// nothing leaks. Base: `t!` raised NullReferenceException on the first
// iteration.
BEZEL_TEST(codegen_nullable_cancellation_token_8298,
           none_and_absent_carrier_leak_200x_spec_7_2) {
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "False True\n";
    const JitResult r = runAotChecked(prog(
        "    for var i in 0..<200 do\n"
        "      var t: CancellationToken? := null;\n"
        "      var a: CancellationToken? := null;\n"
        "      t := CancellationToken.None;\n"
        "      Console.WriteLine($\"{t!.IsCancellationRequested} {a = null}\");\n"
        "    end;\n"));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    std::string diags;
    for (const auto& d : r.diagnostics.diagnostics()) diags += d.message + "\n";
    BEZEL_EXPECT_TRUE(diags.find("LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(diags.find("AddressSanitizer") == std::string::npos);
}

// A `ref` / `out` parameter of type `CancellationToken?` (§22.3): the
// argument is the caller's location, so the None token and `null` written
// or read through it keep their own values. Base: every None read "False".
// The carrier without the by-ref skip wrapped the slot's ADDRESS into the
// carrier and the program failed IR verification (rev-o-8298 finding 1).
BEZEL_TEST(codegen_nullable_cancellation_token_8298,
           none_through_ref_and_out_parameters_spec_22_3) {
    BEZEL_EXPECT_EQ(runAotOut(
        "module M; "
        "public class H "
        "  public Tok: CancellationToken? := null; "
        "  public method Fill(out x: CancellationToken?, none: bool) "
        "    if none then x := CancellationToken.None; else x := null; end; "
        "  end Fill; "
        "end H; "
        "public class P "
        "  private static method Put(out x: CancellationToken?) "
        "    x := CancellationToken.None; "
        "  end Put; "
        "  private static method Clear(ref x: CancellationToken?) "
        "    x := null; "
        "  end Clear; "
        "  private static method Peek(ref x: CancellationToken?): bool "
        "    return x <> null; "
        "  end Peek; "
        "  public static method Main(): int "
        "    var t: CancellationToken? := null; "
        "    Put(out t); "
        "    Console.WriteLine(t <> null); "
        "    Console.WriteLine(Peek(ref t)); "
        "    Clear(ref t); "
        "    Console.WriteLine(t <> null); "
        "    var h := new H(); "
        "    h.Fill(out var a, true); "
        "    h.Fill(out var b, false); "
        "    Console.WriteLine(a <> null); "
        "    Console.WriteLine(b <> null); "
        "    Put(out h.Tok); "
        "    Console.WriteLine(h.Tok <> null); "
        "    return 0; "
        "  end Main; "
        "end P;"),
        "True\nTrue\nFalse\nTrue\nFalse\nTrue");
}

// The same `ref` / `out` parameters reached through a GENERIC formal bound
// to `CancellationToken?` (§22.3, §14.5): a generic method, a generic class's
// method, an interface method through its implementor, and a virtual generic
// method. Base: the None token read "False" in every swap. The carrier without
// the by-ref skip at the generic arms emitted invalid IR (the first three
// shapes) or crashed at run time (the interface shape).
BEZEL_TEST(codegen_nullable_cancellation_token_8298,
           none_through_generic_ref_and_out_parameters_spec_22_3) {
    BEZEL_EXPECT_EQ(runAotOut(
        "module M; "
        "public interface ISrc<T> "
        "  method Load(out x: T, none: bool); "
        "end ISrc<T>; "
        "public class TokSrc: ISrc<CancellationToken?> "
        "  public method Load(out x: CancellationToken?, none: bool) "
        "    if none then x := CancellationToken.None; else x := null; end; "
        "  end Load; "
        "end TokSrc; "
        "public class Cell<T> "
        "  public method Swap(ref a: T, ref b: T) "
        "    var t := a; a := b; b := t; "
        "  end Swap; "
        "end Cell<T>; "
        "public class Base "
        "  public virtual method Swap<U>(ref a: U, ref b: U) "
        "    var t := a; a := b; b := t; "
        "  end Swap; "
        "end Base; "
        "public class Derived: Base "
        "  public override method Swap<U>(ref a: U, ref b: U) "
        "    var t := b; b := a; a := t; "
        "  end Swap; "
        "end Derived; "
        "public class P "
        "  private static method Swap<T>(ref a: T, ref b: T) "
        "    var t := a; a := b; b := t; "
        "  end Swap; "
        "  public static method Main(): int "
        "    var a: CancellationToken? := CancellationToken.None; "
        "    var b: CancellationToken? := null; "
        "    Swap(ref a, ref b); "
        "    Console.WriteLine($\"{a <> null} {b <> null}\"); "
        "    var c := new Cell<CancellationToken?>(); "
        "    c.Swap(ref a, ref b); "
        "    Console.WriteLine($\"{a <> null} {b <> null}\"); "
        "    var o: Base := new Derived(); "
        "    o.Swap(ref a, ref b); "
        "    Console.WriteLine($\"{a <> null} {b <> null}\"); "
        "    var s: ISrc<CancellationToken?> := new TokSrc(); "
        "    s.Load(out a, false); "
        "    s.Load(out b, true); "
        "    Console.WriteLine($\"{a <> null} {b <> null}\"); "
        "    return 0; "
        "  end Main; "
        "end P;"),
        "False True\nTrue False\nFalse True\nFalse True");
}

// An `async` method typed `Task<CancellationToken?>` (§30.1): `return
// CancellationToken.None;` completes the task with a present token and
// `return null;` with the absent value, with and without an `await`
// first. Base: "False" for every read. The carrier without the
// completion's null test read `return null;` as a present token
// (rev-o-8298 finding 2).
BEZEL_TEST(codegen_nullable_cancellation_token_8298,
           none_and_null_through_async_return_spec_30_1) {
    BEZEL_EXPECT_EQ(runAotOut(
        "module M; "
        "public class W "
        "  public static async method Slow(none: bool): Task<CancellationToken?> "
        "    await Task.Delay(1); "
        "    if none then return CancellationToken.None; end; "
        "    return null; "
        "  end Slow; "
        "  public static async method Fast(none: bool): Task<CancellationToken?> "
        "    if none then return CancellationToken.None; end; "
        "    return null; "
        "  end Fast; "
        "end W; "
        "public class P "
        "  public static method Main(): int "
        "    Console.WriteLine(W.Slow(true).Result <> null); "
        "    Console.WriteLine(W.Slow(false).Result <> null); "
        "    Console.WriteLine(W.Fast(true).Result <> null); "
        "    Console.WriteLine(W.Fast(false).Result <> null); "
        "    return 0; "
        "  end Main; "
        "end P;"),
        "True\nFalse\nTrue\nFalse");
}

// BOUNDARY CONTROL (GREEN on the base): values that can only be the `null`
// literal stay ABSENT. A `case` whose arms are all `null` (accepted, see
// sema_object_downcast_not_implicit_6023), at a declaration, an argument, a
// nested join and behind an owned scrutinee, and a static field initialised
// with `null`. RED under the plausible wrong fix that decides presence from
// the SOURCE EXPRESSION's spelling (only a `null` literal source is absent):
// that fix read every row here as present. MEASURED on review rev-m31's
// round-3 compiler (9e5285046): "True" on each of e01/e03/e07 and the static
// field.
BEZEL_TEST(codegen_nullable_cancellation_token_8298,
           null_only_values_stay_absent_spec_7_2) {
    BEZEL_EXPECT_EQ(runAotOut(
        "module M; "
        "public class Holder "
        "  public Tok: CancellationToken?; "
        "  public constructor(init: CancellationToken?) Tok := init; end constructor; "
        "end Holder; "
        "public class W "
        "  public N: int; "
        "  public constructor(n: int) N := n; end constructor; "
        "end W; "
        "public class P "
        "  public static readonly S: CancellationToken? := null; "
        "  private static method Mk(n: int): owned W "
        "    return new W(n); "
        "  end Mk; "
        "  public static method Main(): int "
        "    var x := 1;\n"
        "    var c := true;\n"
        "    var t: CancellationToken? := (case x of 1 => null, _ => null);\n"
        "    var h := new Holder((case x of 1 => null, _ => null));\n"
        "    var e: CancellationToken? := (if c then (case x of 1 => null, _ => null) else null);\n"
        "    var m: CancellationToken? := (if c then (case x of 1 => null, _ => null) else CancellationToken.None);\n"
        "    var o: CancellationToken? := (case Mk(1).N of 1 => null, _ => null);\n"
        "    Console.WriteLine($\"{t <> null} {t = null} {h.Tok <> null} {e <> null} {m <> null} {o <> null} {S <> null}\");\n"
        "    return 0; "
        "  end Main; "
        "end P;"),
        "False True False False False False False");
}
