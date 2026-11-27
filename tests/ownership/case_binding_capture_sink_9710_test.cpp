// Spec-derived tests for issue #9710 — §28.3.8 (v0.360) *Announcement-erasing
// positions (the sink rule)* for a closure that captures a `case` PATTERN
// BINDING that is a borrow.
//
// §35.5 *The borrowing match* (v0.360): "a pattern binding is a borrow whose
// source is the scrutinee's source … for borrow-bearing and owning choices,
// class-typed payload bindings are borrows"; §19.3 reads a record destructure
// and a binding beneath a nested pattern the same way. §28.3.8 provenance
// clause 1: a lambda literal contributes "a captured borrowed local or
// parameter that binding's source", and the sink rule: "While its source set
// is non-empty, a function value may not be stored in a field, in any
// collection, in a property or indexer, or through an `out` or `ref`
// parameter, may not be returned from the enclosing method".
//
// #6630 rejected the `this`-capture spelling of the same shape. The arm-
// binding spelling — the borrowed payload taken OUT of `this`, a field, a
// parameter or a local — compiled clean, and every reject row below was
// MEASURED on r30-c1 @ de643073e as accepted and, at run time under ASan, a
// heap-use-after-free (the closure reads `b.v` after `bx` is disposed).
//
// Every reject row asserts the diagnostic text, not just `!r.ran`.
//
// per §28.3.8 (v0.360) sink rule, provenance clause 1; §35.5; §19.3

#include <string>

#include "support/aot_result_asserts.hpp"   // diagnosticMessageContains
#include "support/aot_support.hpp"          // runAot
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

// The sink-rule citation every capture rejection carries.
static const char* kSinkRule = "(§28.3 sink rule, v0.340";
// The reason the #9710 leg gives for a captured borrowed pattern binding.
static const char* kBindingReason =
    "a pattern binding that the match does not transfer is a borrow whose "
    "source is the scrutinee's source (§19.3, §35.5)";

// #9710's own repro: `case this of Has(b) => xs.Add(lambda() => b.v)` in a
// member of a borrow-bearing choice. MEASURED on r30-c1 @ de643073e: accepted,
// and the closures read `b.v` after `bx` was disposed (heap-use-after-free).
// per §28.3.8 (v0.360) sink rule, §35.5, §19.3
BEZEL_TEST(case_binding_capture_sink_9710, issue_repro_case_this_arm_capture_added_to_collection) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice Slot Empty, Has(b: Box);\n"
    "  public method RegN(xs: Array<() -> int>): int\n"
    "    case this of\n"
    "      Has(b) => xs.Add(lambda() => b.v),\n"
    "      Empty => xs.Add(lambda() => 0)\n"
    "    end case;\n"
    "    return xs.Count;\n"
    "  end RegN;\n"
    "end Slot;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      using var bx := new Box(i);\n"
    "      var sl := Slot.Has(bx);\n"
    "      total := total + sl.RegN(fs);\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var f in fs do total := total + f(); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "closure stored in a collection (`.Add(...)`) captures `b`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kBindingReason));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkRule));
}

// The scrutinee is a FIELD (`case _s of`, an owning choice held by a class).
// The arm binding borrows the field's payload; the holder is disposed each
// iteration. MEASURED on the base: accepted, heap-use-after-free.
// per §28.3.8 (v0.360) sink rule, §35.5, §19.3
BEZEL_TEST(case_binding_capture_sink_9710, field_scrutinee_binding_capture_added_to_collection) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice OSlot Empty, Has(owned b: Box);\n"
    "end OSlot;\n"
    "public class Holder\n"
    "  private _s: OSlot;\n"
    "  public constructor(owned s: OSlot)\n"
    "    _s := move s;\n"
    "  end constructor;\n"
    "  public method Reg(xs: Array<() -> int>)\n"
    "    case _s of\n"
    "      Has(b) => xs.Add(lambda() => b.v),\n"
    "      Empty => xs.Add(lambda() => 0)\n"
    "    end case;\n"
    "  end Reg;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      using var h := new Holder(OSlot.Has(new Box(i)));\n"
    "      h.Reg(fs);\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var f in fs do total := total + f(); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "closure stored in a collection (`.Add(...)`) captures `b`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kBindingReason));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkRule));
}

// The scrutinee is a borrowed PARAMETER of a static method (no receiver).
// MEASURED on the base: accepted, heap-use-after-free.
// per §28.3.8 (v0.360) sink rule, §35.5, §19.3
BEZEL_TEST(case_binding_capture_sink_9710, parameter_scrutinee_binding_capture_added_to_collection) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice Slot Empty, Has(b: Box);\n"
    "end Slot;\n"
    "public class Program\n"
    "  public static method Reg(s: Slot, xs: Array<() -> int>)\n"
    "    case s of\n"
    "      Has(b) => xs.Add(lambda() => b.v),\n"
    "      Empty => xs.Add(lambda() => 0)\n"
    "    end case;\n"
    "  end Reg;\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      using var bx := new Box(i);\n"
    "      Reg(Slot.Has(bx), fs);\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var f in fs do total := total + f(); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "closure stored in a collection (`.Add(...)`) captures `b`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kBindingReason));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkRule));
}

// A binding beneath a NESTED pattern (`W(Has(b))`) is a borrow at every level
// (§19.3). MEASURED on the base: accepted, heap-use-after-free.
// per §28.3.8 (v0.360) sink rule, §35.5, §19.3
BEZEL_TEST(case_binding_capture_sink_9710, nested_pattern_binding_capture_added_to_collection) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice Slot Empty, Has(b: Box);\n"
    "end Slot;\n"
    "public choice Outer None, W(s: Slot);\n"
    "end Outer;\n"
    "public class Program\n"
    "  public static method Reg(o: Outer, xs: Array<() -> int>)\n"
    "    case o of\n"
    "      W(Has(b)) => xs.Add(lambda() => b.v),\n"
    "      _ => xs.Add(lambda() => 0)\n"
    "    end case;\n"
    "  end Reg;\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      using var bx := new Box(i);\n"
    "      Reg(Outer.W(Slot.Has(bx)), fs);\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var f in fs do total := total + f(); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "closure stored in a collection (`.Add(...)`) captures `b`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kBindingReason));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkRule));
}

// A RECORD destructure (`Pair(b, _)`) of a class-typed component: §9.7
// "Reference-typed fields in records are always borrows". MEASURED on the
// base: accepted, heap-use-after-free.
// per §28.3.8 (v0.360) sink rule, §35.5, §19.3
BEZEL_TEST(case_binding_capture_sink_9710, record_destructure_class_field_capture_added_to_collection) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public record Pair(B: Box, N: int);\n"
    "public class Program\n"
    "  public static method Reg(p: Pair, xs: Array<() -> int>)\n"
    "    case p of\n"
    "      Pair(b, _) => xs.Add(lambda() => b.v)\n"
    "    end case;\n"
    "  end Reg;\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      using var bx := new Box(i);\n"
    "      Reg(new Pair(bx, i), fs);\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var f in fs do total := total + f(); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "closure stored in a collection (`.Add(...)`) captures `b`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kBindingReason));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkRule));
}

// A `case` EXPRESSION arm whose value is the capturing lambda, returned from
// the method. MEASURED on the base: accepted, heap-use-after-free.
// per §28.3.8 (v0.360) sink rule, §35.5, §19.3
BEZEL_TEST(case_binding_capture_sink_9710, case_expression_arm_lambda_returned) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice Slot Empty, Has(b: Box);\n"
    "  public method Get(): () -> int\n"
    "    return (case this of\n"
    "      Has(b) => lambda() => b.v,\n"
    "      Empty => lambda() => 0);\n"
    "  end Get;\n"
    "end Slot;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      using var bx := new Box(i);\n"
    "      fs.Add(Slot.Has(bx).Get());\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var f in fs do total := total + f(); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "closure returned from the method captures `b`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kBindingReason));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkRule));
}

// A `case` EXPRESSION arm whose value is the capturing lambda, passed straight
// to `.Add`. MEASURED on the base: accepted, heap-use-after-free.
// per §28.3.8 (v0.360) sink rule, §35.5, §19.3
BEZEL_TEST(case_binding_capture_sink_9710, case_expression_arm_lambda_added_to_collection) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice Slot Empty, Has(b: Box);\n"
    "end Slot;\n"
    "public class Program\n"
    "  public static method Reg(s: Slot, xs: Array<() -> int>)\n"
    "    xs.Add((case s of Has(b) => lambda() => b.v, Empty => lambda() => 0));\n"
    "  end Reg;\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      using var bx := new Box(i);\n"
    "      Reg(Slot.Has(bx), fs);\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var f in fs do total := total + f(); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "closure stored in a collection (`.Add(...)`) captures `b`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kBindingReason));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkRule));
}

// The capturing lambda stored into a FIELD from a block arm. MEASURED on the
// base: accepted, heap-use-after-free.
// per §28.3.8 (v0.360) sink rule, §35.5, §19.3
BEZEL_TEST(case_binding_capture_sink_9710, binding_capture_stored_in_field) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice Slot Empty, Has(b: Box);\n"
    "end Slot;\n"
    "public class Keeper\n"
    "  public f: () -> int;\n"
    "  public constructor()\n"
    "    f := lambda() => 0;\n"
    "  end constructor;\n"
    "  public method Take(s: Slot)\n"
    "    case s of\n"
    "      Has(b) => do f := lambda() => b.v; end,\n"
    "      Empty => ()\n"
    "    end case;\n"
    "  end Take;\n"
    "end Keeper;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    var k := new Keeper();\n"
    "    var total := 0;\n"
    "    var i := 0;\n"
    "    while i < 200 do\n"
    "      using var bx := new Box(i);\n"
    "      k.Take(Slot.Has(bx));\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    total := k.f();\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "closure stored in `f` captures `b`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kBindingReason));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkRule));
}

// The scrutinee is a LOCAL of a borrow-bearing choice in the loop body; the
// collection is declared outside the loop. MEASURED on the base: accepted,
// heap-use-after-free.
// per §28.3.8 (v0.360) sink rule, §35.5, §19.3
BEZEL_TEST(case_binding_capture_sink_9710, local_scrutinee_binding_capture_added_to_collection) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice Slot Empty, Has(b: Box);\n"
    "end Slot;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    var fs := new Array<() -> int>();\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      using var bx := new Box(i);\n"
    "      var sl := Slot.Has(bx);\n"
    "      case sl of\n"
    "        Has(b) => fs.Add(lambda() => b.v),\n"
    "        Empty => ()\n"
    "      end case;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var f in fs do total := total + f(); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "closure stored in a collection (`.Add(...)`) captures `b`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kBindingReason));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSinkRule));
}

// The capturing lambda stored into a function-typed RECORD COMPONENT (§28.3.8
// *Function-typed holders*: "an argument for a record component at every call
// of the record's generated primary constructor"). MEASURED on the base:
// accepted, heap-use-after-free.
// per §28.3.8 (v0.360) sink rule, §35.5, §19.3
BEZEL_TEST(case_binding_capture_sink_9710, binding_capture_stored_in_record_component) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice Slot Empty, Has(b: Box);\n"
    "end Slot;\n"
    "public record Cb(F: () -> int);\n"
    "public class Program\n"
    "  public static method Mk(s: Slot): Cb\n"
    "    var c := new Cb(lambda() => 0);\n"
    "    case s of\n"
    "      Has(b) => c := new Cb(lambda() => b.v),\n"
    "      Empty => ()\n"
    "    end case;\n"
    "    return c;\n"
    "  end Mk;\n"
    "  public static method Main()\n"
    "    var fs := new Array<Cb>();\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      using var bx := new Box(i);\n"
    "      fs.Add(Mk(Slot.Has(bx)));\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    for var c in fs do total := total + c.F(); end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "a capture-bearing function value may not be stored in the record component `F` — it captures `b`, a pattern binding that is a borrow"));
}

// CONTROL: the capturing lambda never reaches a sink — it is invoked where it
// is formed (§28.3.8: "it may be immediately invoked"). 200 iterations.
// per §28.3.8 (v0.360) sink rule, §35.5, §19.3
BEZEL_TEST(case_binding_capture_sink_9710, binding_capture_invoked_in_place_stays_legal) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice Slot Empty, Has(b: Box);\n"
    "end Slot;\n"
    "public class Program\n"
    "  public static method Sum(s: Slot): int\n"
    "    var t := 0;\n"
    "    case s of\n"
    "      Has(b) => t := (lambda() => b.v)(),\n"
    "      Empty => t := 0\n"
    "    end case;\n"
    "    return t;\n"
    "  end Sum;\n"
    "  public static method Main()\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      using var bx := new Box(i);\n"
    "      total := total + Sum(Slot.Has(bx));\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("19900\n"));
}

// CONTROL: the `case` is INSIDE the stored lambda, so `b` is the lambda's own
// binding, re-bound per invocation, and the lambda is capture-free (§28.3.8:
// "A capture-free function value is admitted at each of those positions").
// per §28.3.8 (v0.360) sink rule, §35.5, §19.3
BEZEL_TEST(case_binding_capture_sink_9710, binding_declared_inside_the_lambda_is_not_a_capture) {
    std::string src =
    "module M;\n"
    "import System;\n"
    "public class Box\n"
    "  public v: int;\n"
    "  public constructor(x: int)\n"
    "    v := x;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public choice Slot Empty, Has(b: Box);\n"
    "end Slot;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    var fs := new Array<(Slot) -> int>();\n"
    "    fs.Add(lambda(s: Slot) => (case s of Has(b) => b.v, Empty => 0));\n"
    "    var i := 0;\n"
    "    var total := 0;\n"
    "    while i < 200 do\n"
    "      using var bx := new Box(i);\n"
    "      total := total + fs[0](Slot.Has(bx));\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(total);\n"
    "  end Main;\n"
    "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("19900\n"));
}
