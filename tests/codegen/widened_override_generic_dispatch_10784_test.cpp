// Regression test for issue #10784 — a call through a BASE-typed receiver of
// a GENERIC class ran the BASE body when the receiver's class declares a
// §12.1 WIDENED override (`T?` where the overridden member declares `T`).
//
// THE RULE (§12.1, v0.363): "an override may declare a parameter as `T?`
// where the overridden member declares `T` — the same contravariant
// nullability widening §11.2 grants interface implementations", and "An
// `override` matches exactly one virtual member (an inherited override and
// the member it overrides being one)". So the widened override IS the member
// at the derived class, and §12 dispatch runs it for a derived receiver
// whatever the receiver's static type.
//
// THE REGRESSION. narrow #10763 (§14.1) routed EVERY virtual call of a generic
// class to `emitVirtualGenericDispatch` (#580), which picks each candidate
// class's body with `findMethodBySignature`. That matcher compared the
// override's parameters to the base's with equal nullability only, so a
// widened override matched nothing at its own level, the walk reached the
// base declaration (an exact self-match), and the base body ran. Before
// #10763 such a call used the vtable slot, which holds the override.
// MEASURED: `type_param_identity_6315.override_widened_same_parameter_nested_accepted_spec_12_1`
// passes on 0170a3717 and fails on r30-c1 (`derived\nbase\n`); with
// #10763's hunk alone reverted from r30-c1 it passes again.
//
// The value-type rows also pin the second half of the fix: the widened
// override's `int?` formal needs the `int` argument wrapped (#5090), and
// the dispatch used to wrap the ONE shared argument list, so the branch's
// call shape disagreed with the default's and the whole dispatch was
// abandoned (MEASURED with only the matcher fixed: `base`).
//
// Every row but the last is RED on r30-c1 and GREEN with the fix (the
// last is a boundary control, named below). The admitting twins
// (§12.1's "it overrides the exact one alone" tie-break, the receivers
// that run the base body) are green on both arms and are corpus candidates,
// not rows here.
//
// ORACLE: `runAotChecked` (generated-code ASan + LSan), 200 iterations
// inside the program, exact stdout and exit code.
//
// per §12, §12.1, §14.1, §28.9 (issue #10784)

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// A VALUE-type widening (`int?` over `T` at `int`) by a non-generic class
// below a generic base, receivers alternating between the base and the
// derived class. Derived results carry a two-letter prefix, so the length sum
// counts which body ran: 690 + 100 with the override, 690 on r30-c1.
BEZEL_TEST(widened_override_generic_dispatch_10784,
           value_widening_override_runs_for_base_typed_receiver_12_1) {
    expectClean(runAotChecked(R"(
module M;
public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: T): string => "b" + x.ToString();
end VB;
public class E: VB<int>
  public constructor() end constructor;
  public override method M(x: int?): string
    if x = null then return "dnull"; end if;
    return "dd" + x!.ToString();
  end M;
end E;
public class Program
  public static method Main(): int
    var i := 0;
    var n := 0;
    while i < 200 do
      var b: VB<int> := new VB<int>();
      if i mod 2 = 0 then b := new E(); end if;
      var r := b.M(i);
      n := n + r.Length;
      i := i + 1;
    end while;
    Console.WriteLine(n.ToString());
    return 0;
  end Main;
end Program;
)"), "790\n");
}

// A REFERENCE-type widening over a heap string, the override returning a
// different parameter than the base body: 790 with the override, 590 on
// r30-c1 (the base body returned `a` for every receiver).
BEZEL_TEST(widened_override_generic_dispatch_10784,
           string_widening_override_returns_its_own_choice_12_1_28_9) {
    expectClean(runAotChecked(R"(
module M;
public class Picker<T>
  public constructor() end constructor;
  public virtual method Pick(a: T, b: T, c: bool): T
    if c then return a; end if;
    return b;
  end Pick;
end Picker;
public class Sub: Picker<string>
  public constructor() end constructor;
  public override method Pick(a: string?, b: string, c: bool): string
    if a = null then return b; end if;
    if c then return b; end if;
    return a!;
  end Pick;
end Sub;
public class Program
  static method Make(i: int): owned Picker<string>
    if i mod 2 = 0 then return new Sub(); end if;
    return new Picker<string>();
  end Make;
  static method Once(i: int): int
    var p := Make(i);
    var r := p.Pick("a" + i.ToString(), "bb" + i.ToString(), true);
    return r.Length;
  end Once;
  public static method Main(): int
    var i := 0;
    var n := 0;
    while i < 200 do
      n := n + Once(i);
      i := i + 1;
    end while;
    Console.WriteLine(n.ToString());
    return 0;
  end Main;
end Program;
)"), "790\n");
}

// A THREE-level generic chain whose leaf widens below a pass-through
// override (§12.1: "an override matches against the nearest overridden
// declaration"). r30-c1 ran the middle class's body for the leaf.
BEZEL_TEST(widened_override_generic_dispatch_10784,
           generic_chain_leaf_widening_override_runs_12_1_14_1) {
    expectClean(runAotChecked(R"(
module M;
public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: T): string => "base";
end VB;
public class Mid<U>: VB<Array<U>>
  public constructor() end constructor;
  public override method M(x: Array<U>): string => "mid";
end Mid;
public class Leaf<W>: Mid<W>
  public constructor() end constructor;
  public override method M(x: Array<W>?): string => "leaf";
end Leaf;
public class Program
  public static method Main(): int
    var a: Array<int> := [1];
    var i := 0;
    var leaves := 0;
    while i < 200 do
      var b: VB<Array<int>> := new Leaf<int>();
      if b.M(a) = "leaf" then leaves := leaves + 1; end if;
      i := i + 1;
    end while;
    Console.WriteLine(leaves.ToString());
    var m: VB<Array<int>> := new Mid<int>();
    Console.WriteLine(m.M(a));
    return 0;
  end Main;
end Program;
)"), "200\nmid\n");
}

// The value-type widening in an UNPINNED generic subclass (`E<U>: VB<int>`,
// reviewer probe q14). Checks VALUES for both receiver kinds: an E receiver
// runs the override with its own argument, and a plain VB<int> receiver at
// the same call site keeps the base body with its own argument. r30-c1 ran
// the base body for E (b0,b14,b28); fe0fec2ea sent the whole call site to the
// vtable slot, whose widening thunk read the int from the wrong bytes for
// BOTH kinds (dnull,b4,d14,b4,...; #10788).
BEZEL_TEST(widened_override_generic_dispatch_10784,
           unpinned_generic_subclass_value_widening_values_12_1_14_1) {
    expectClean(runAotChecked(R"(
module M;
public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: T): string => "b" + x.ToString();
end VB;
public class E<U>: VB<int>
  public constructor() end constructor;
  public override method M(x: int?): string
    if x = null then return "dnull"; end if;
    return "d" + x!.ToString();
  end M;
end E;
public class Program
  public static method Main(): int
    var s := "";
    var i := 0;
    while i < 6 do
      var b: VB<int> := new VB<int>();
      if i mod 2 = 0 then b := new E<string>(); end if;
      s := s + b.M(i * 7) + ",";
      i := i + 1;
    end while;
    var e := new E<bool>();
    s := s + e.M(41) + "," + e.M(null);
    Console.WriteLine(s);
    return 0;
  end Main;
end Program;
)"), "d0,b7,d14,b21,d28,b35,d41,dnull\n");
}

// BOUNDARY CONTROL (green on r30-c1, reviewer probe q04d): a program that
// only DECLARES an unpinned generic widened override (`Sub<U>:
// Picker<string>`) and calls through plain Picker<string> receivers, 200x
// over heap strings. The plausible wrong fix this pins is fe0fec2ea's: once
// the matcher saw Sub<U>'s override, the unenumerable candidate sent the
// whole call site to the vtable slot, i.e. #10763's erased template, and
// the program aborted with a §28.9 over-release (exit 134).
BEZEL_TEST(widened_override_generic_dispatch_10784,
           declared_unpinned_widening_keeps_base_receivers_on_dispatch_28_9) {
    expectClean(runAotChecked(R"(
module M;
public class Picker<T>
  public constructor() end constructor;
  public virtual method Pick(a: T, b: T): T => a;
end Picker;
public class Sub<U>: Picker<string>
  public constructor() end constructor;
  public override method Pick(a: string?, b: string): string
    if a = null then return b; end if;
    return b + a!;
  end Pick;
end Sub;
public class Program
  public static method Main(): int
    var i := 0;
    var n := 0;
    while i < 200 do
      var p: Picker<string> := new Picker<string>();
      n := n + p.Pick("a" + i.ToString(), "bb").Length;
      i := i + 1;
    end while;
    Console.WriteLine(n.ToString());
    return 0;
  end Main;
end Program;
)"), "690\n");
}
