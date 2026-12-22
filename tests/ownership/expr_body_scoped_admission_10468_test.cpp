// Regression tests for issue #10468 (and #8825) — §28.14, caller side, at an
// expression-bodied method (v0.366).
//
// "A bounding object that is none of the admitted resolutions — a plain
// expression, a parameter, a returned value that reaches no admitted slot —
// admits no capture-bearing arguments".
//
// THE DEFECT. An expression-bodied method `M(): T => E` is exactly `return E`
// (§5.11), but the pass that queues the admission walked statements only. So
// `=> new H(Get)` compiled where `return new H(Get);` is rejected, and the
// closure read a freed receiver. The same walk reads §28.6's receiver rule at
// a method-reference formation (row 7).
//
// Rows 1 to 7 compile on the base. Row 8 is the suite's one base-green
// control: it is red under a fix that runs the admission without telling it
// the extension's receiver type, which counts every receiver as a borrow.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

const char* kNoBound =
    "a capture-bearing closure is not admitted here: the call's bounding "
    "object does not resolve to a `using var`/`await using var` local or to "
    "`this`";

void expectReject(const JitResult& r, const char* diagnostic) {
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, diagnostic));
}

}  // namespace

// 1 — issue #10468's program: `h` reads the receiver `holder.p := …` freed.
BEZEL_TEST(expr_body_scoped_admission_10468,
           returned_constructor_of_method_group_rejected_spec_28_14_27_6) {
    expectReject(
        runAot(
            "module M;\n"
            "public class H\n"
            "  private scoped cb: () -> int;\n"
            "  public constructor(scoped f: () -> int) this.cb := f; end constructor;\n"
            "  public method Run(): int => cb();\n"
            "end H;\n"
            "public class P\n"
            "  public v: int;\n"
            "  public constructor() v := 0; end constructor;\n"
            "  public method Get(): int => v;\n"
            "  public method Make(): owned H => new H(Get);\n"
            "end P;\n"
            "public class Holder\n"
            "  public owned p: P;\n"
            "  public constructor() p := new P(); end constructor;\n"
            "  public method Make(): owned H => p.Make();\n"
            "end Holder;\n"
            "public static class Program\n"
            "  public static method Main(): int\n"
            "    var holder := new Holder();\n"
            "    var h := holder.Make();\n"
            "    holder.p := new P();\n"
            "    Console.WriteLine(h.Run());\n"
            "    return 0;\n"
            "  end Main;\n"
            "end Program;\n"),
        kNoBound);
}

// 2 — issue #8825's program: `Wrap`'s reader keeps `Make`'s dead local.
BEZEL_TEST(expr_body_scoped_admission_10468,
           returned_scoped_construction_over_parameter_rejected_spec_28_14) {
    expectReject(
        runAot(
            "module T;\n"
            "public class Box\n"
            "  public v: int;\n"
            "  public constructor(x: int) v := x; end;\n"
            "end;\n"
            "public class B\n"
            "  private src: Box;\n"
            "  public constructor(scoped s: Box) src := s; end;\n"
            "  public method Get(): int => src.v;\n"
            "end;\n"
            "public static class Program\n"
            "  public static method Wrap(s: Box): owned B => new B(scoped s);\n"
            "  public static method Make(): owned B\n"
            "    var bx := new Box(3);\n"
            "    return Wrap(bx);\n"
            "  end;\n"
            "  public static method Main(): int\n"
            "    using var k := Make();\n"
            "    Console.Write(k.Get());\n"
            "    return 0;\n"
            "  end;\n"
            "end;\n"),
        kNoBound);
}

// 3 — a borrow field's event source outlives `this`.
BEZEL_TEST(expr_body_scoped_admission_10468,
           subscription_on_borrowed_source_rejected_spec_28_14_form_4) {
    expectReject(
        runAot(
            "module M;\n"
            "import System.Collections;\n"
            "public class Q\n"
            "  private _b: EventSource<int>;\n"
            "  public constructor(b: EventSource<int>) _b := b; end constructor;\n"
            "  public method Hit(n: int) end Hit;\n"
            "  public method Go(): owned Subscription => _b.Subscribe(lambda(x) => this.Hit(x));\n"
            "end Q;\n"
            "public class Program\n"
            "  public static method Main() Console.WriteLine(1); end Main;\n"
            "end Program;\n"),
        kNoBound);
}

// 4 — the unbound temporary dies at the end of the full expression.
BEZEL_TEST(expr_body_scoped_admission_10468,
           fresh_producer_at_scoped_parameter_rejected_spec_28_14_9_7) {
    expectReject(
        runAot(
            "module M;\n"
            "public class S1\n"
            "  public v: int := 0;\n"
            "  public constructor() end constructor;\n"
            "end S1;\n"
            "public class B\n"
            "  private _s: S1;\n"
            "  public constructor(scoped s: S1) _s := s; end constructor;\n"
            "end B;\n"
            "public class P\n"
            "  public static method Make(): owned B => new B(scoped new S1());\n"
            "end P;\n"
            "public class Program\n"
            "  public static method Main() Console.WriteLine(1); end Main;\n"
            "end Program;\n"),
        "a fresh producer cannot source a `scoped` borrow parameter");
}

// 5 — an extension body's receiver is the extended value.
BEZEL_TEST(expr_body_scoped_admission_10468,
           extension_body_over_class_receiver_rejected_spec_28_14_26_7) {
    expectReject(
        runAot(
            "module M;\n"
            "public class H\n"
            "  private scoped cb: () -> int;\n"
            "  public constructor(scoped f: () -> int) this.cb := f; end constructor;\n"
            "  public method Run(): int => cb();\n"
            "end H;\n"
            "public class C1\n"
            "  public v: int := 3;\n"
            "  public constructor() end constructor;\n"
            "  public method G(): int => v;\n"
            "end C1;\n"
            "extension C1\n"
            "  public method Make(): owned H => new H(this.G);\n"
            "end extension;\n"
            "public class Program\n"
            "  public static method Main() Console.WriteLine(1); end Main;\n"
            "end Program;\n"),
        kNoBound);
}

// 6 — a generic value kind's receiver is judged at each instantiation.
BEZEL_TEST(expr_body_scoped_admission_10468,
           generic_record_receiver_rejected_at_instantiation_spec_28_14_9_4) {
    expectReject(
        runAot(
            "module M;\n"
            "public class H\n"
            "  private scoped cb: () -> int;\n"
            "  public constructor(scoped f: () -> int) this.cb := f; end constructor;\n"
            "  public method Run(): int => cb();\n"
            "end H;\n"
            "public class C1\n"
            "  public v: int := 3;\n"
            "  public constructor() end constructor;\n"
            "  public method G(): int => v;\n"
            "end C1;\n"
            "public interface IGet\n"
            "  method Get(): int;\n"
            "end IGet;\n"
            "record Rec<T>(x: T) where T: class, IGet\n"
            "  public method Read(): int => x.Get();\n"
            "  public method Make(): owned H => new H(Read);\n"
            "end Rec;\n"
            "public class CG: IGet\n"
            "  public constructor() end constructor;\n"
            "  public method Get(): int => 1;\n"
            "end CG;\n"
            "public class Program\n"
            "  public static method Main()\n"
            "    var c := new CG();\n"
            "    var r := new Rec<CG>(c);\n"
            "    using var h := r.Make();\n"
            "    Console.WriteLine(h.Run());\n"
            "  end Main;\n"
            "end Program;\n"),
        "whose receiver value holds borrows");
}

// 7 — "every receiver-side rule of the call the formation resolves as is
// read at the formation" (§27.6), here §28.6 *Who may call Dispose()*.
BEZEL_TEST(expr_body_scoped_admission_10468,
           dispose_reference_through_borrow_field_rejected_spec_28_6_27_6) {
    expectReject(
        runAot(
            "module M;\n"
            "public class Res\n"
            "  public constructor() end constructor;\n"
            "  destructor\n"
            "  end destructor;\n"
            "end Res;\n"
            "public class Q\n"
            "  private _r: Res;\n"
            "  public constructor(r: Res) _r := r; end constructor;\n"
            "  private method T(f: () -> ()): int return 1; end T;\n"
            "  public method Go(): int => T(_r.Dispose);\n"
            "end Q;\n"
            "public class Program\n"
            "  public static method Main() Console.WriteLine(1); end Main;\n"
            "end Program;\n"),
        "cannot call `Dispose()` through a field read");
}

// 8 — control: a value-shaped receiver is captured by copy, so the closure is
// capture-free and always admitted (§27.6, §9.4).
BEZEL_TEST(expr_body_scoped_admission_10468,
           control_value_shaped_extension_receiver_admitted_spec_27_6) {
    auto r = runAotChecked(
        "module M;\n"
        "public class H\n"
        "  private scoped cb: () -> int;\n"
        "  public constructor(scoped f: () -> int) this.cb := f; end constructor;\n"
        "  public method Run(): int => cb();\n"
        "end H;\n"
        "public class C1\n"
        "  public v: int := 3;\n"
        "  public constructor() end constructor;\n"
        "  public method G(): int => v;\n"
        "end C1;\n"
        "extension int\n"
        "  public method Me(): int => this;\n"
        "  public method Make(): owned H => new H(this.Me);\n"
        "end extension;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var total := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var n := i;\n"
        "      using var h := n.Make();\n"
        "      total := total + h.Run();\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("19900\n"));
}
