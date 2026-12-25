// Regression test for issue #10788 — a §12.1 override reached through the
// CLASS-VTABLE slot read its argument from the WRONG BYTES, so the override
// saw a garbage value instead of the caller's.
//
// THE RULE (§12.1, v0.363): "an override may declare a parameter as `T?`
// where the overridden member declares `T` — the same contravariant
// nullability widening §11.2 grants interface implementations". The override
// is the member at the derived class, so it must receive the argument's
// VALUE (§12: dispatch runs the most-derived override).
//
// THE DEFECT. `declareVtables` gives one UNIFORM ABI to a widened virtual
// slot family (#1592): every contributing class's slot holds either the
// widened override's own body or an unboxing adapter thunk, so the slot's
// parameter at the widened position is the tagged `{i8 hasValue, T}` carrier.
// `emitMethodCall` built every call to such a slot against that same uniform
// ABI — but only when NO generic substitution was active
// (`subst_.llvmTypes().empty()`). A receiver whose type is a generic
// INSTANTIATION has one active (the receiver's own type arguments), so the
// guard skipped the boxing exactly on the vtable path a #5247-unbound generic
// candidate forces: the slot holds the uniform (wide) function, the call
// passed the NARROW value, and the callee read the argument from the wrong
// bytes.
//
// MEASURED on the base (r30-c1 @ d8a03919d), the issue's own repro: the
// program printed `b0,e0,g14,b0,e0,g14,` where the caller's values are
// `b0,e5,g10,b15,e20,g25,` — EVERY receiver at that call site read a wrong
// argument, not only the widened one (the family's uniform ABI is wide, so
// the EXACT override's slot holds the unboxing thunk too).
//
// ORACLE: `runAot` for the value rows, `runAotChecked` (generated-code
// ASan + LSan) for the 200-iteration row; exact stdout and exit code.
//
// per §12, §12.1, §14.1, §28.9 (issue #10788)

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// The issue's repro: a generic base whose virtual member takes the type
// parameter, an UNPINNED generic subclass that WIDENS it (`int?` over `T` at
// `int`), and a second unpinned generic subclass that overrides it EXACTLY.
// The base-typed receiver alternates between the base, the widened subclass
// and the exact subclass, so every value in the output is the caller's.
//
// Base (r30-c1): `b0,e0,g14,b0,e0,g14,` — the widened subclass saw 0 instead
// of 5/20, the exact subclass saw 14 instead of 10/25, and the base's own
// receivers saw 0 instead of 15.
BEZEL_TEST(vtable_slot_argument_values_10788,
           widened_and_exact_override_read_the_callers_value_spec_12_1) {
    expectClean(runAot(R"(
module M;
public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: T): string => "b" + x.ToString();
end VB;
public class E<U>: VB<int>
  public constructor() end constructor;
  public override method M(x: int?): string
    if x = null then return "enull"; end if;
    return "e" + x!.ToString();
  end M;
end E;
public class G<U>: VB<int>
  public constructor() end constructor;
  public override method M(x: int): string => "g" + x.ToString();
end G;
public class Program
  public static method Main(): int
    var s := "";
    var i := 0;
    while i < 6 do
      var b: VB<int> := new VB<int>();
      if i mod 3 = 1 then b := new E<string>(); end if;
      if i mod 3 = 2 then b := new G<bool>(); end if;
      s := s + b.M(i * 5) + ",";
      i := i + 1;
    end while;
    Console.WriteLine(s);
    return 0;
  end Main;
end Program;
)"), "b0,e5,g10,b15,e20,g25,\n");
}

// The same family, but the base's member declares a CONCRETE value type
// (`int`), so the uniform carrier is that type's own (`{i8, i32}`) rather
// than the type parameter's placeholder. Base: `b0,e0,g14,b0,e0,g14,`.
BEZEL_TEST(vtable_slot_argument_values_10788,
           concrete_value_param_widened_override_reads_the_callers_value_spec_12_1) {
    expectClean(runAot(R"(
module M;
public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: int): string => "b" + x.ToString();
end VB;
public class E<U>: VB<int>
  public constructor() end constructor;
  public override method M(x: int?): string
    if x = null then return "enull"; end if;
    return "e" + x!.ToString();
  end M;
end E;
public class G<U>: VB<int>
  public constructor() end constructor;
  public override method M(x: int): string => "g" + x.ToString();
end G;
public class Program
  public static method Main(): int
    var s := "";
    var i := 0;
    while i < 6 do
      var b: VB<int> := new VB<int>();
      if i mod 3 = 1 then b := new E<string>(); end if;
      if i mod 3 = 2 then b := new G<bool>(); end if;
      s := s + b.M(i * 5) + ",";
      i := i + 1;
    end while;
    Console.WriteLine(s);
    return 0;
  end Main;
end Program;
)"), "b0,e5,g10,b15,e20,g25,\n");
}

// A RECORD argument: the widened carrier holds the record's own struct, so
// the value crosses as a struct, not as an integer. Base: `b0,e0,g14,...`.
BEZEL_TEST(vtable_slot_argument_values_10788,
           record_param_widened_override_reads_the_callers_value_spec_12_1) {
    expectClean(runAot(R"(
module M;
public record R
  public V: int;
  public constructor(v: int) V := v; end constructor;
end R;
public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: R): string => "b" + x.V.ToString();
end VB;
public class E<U>: VB<int>
  public constructor() end constructor;
  public override method M(x: R?): string => "e" + x!.V.ToString();
end E;
public class G<U>: VB<int>
  public constructor() end constructor;
  public override method M(x: R): string => "g" + x.V.ToString();
end G;
public class Program
  public static method Main(): int
    var s := "";
    var i := 0;
    while i < 6 do
      var b: VB<int> := new VB<int>();
      if i mod 3 = 1 then b := new E<string>(); end if;
      if i mod 3 = 2 then b := new G<bool>(); end if;
      s := s + b.M(new R(i * 5)) + ",";
      i := i + 1;
    end while;
    Console.WriteLine(s);
    return 0;
  end Main;
end Program;
)"), "b0,e5,g10,b15,e20,g25,\n");
}

// 200 iterations under the checked oracle (generated-code ASan + LSan): the
// override must see the caller's value on EVERY iteration, for every
// receiver kind at that call site. The base matched 1 of the 200 (only the
// first receiver, whose wrong bytes happened to read 0); with the fix all
// 200 match.
BEZEL_TEST(vtable_slot_argument_values_10788,
           widened_override_value_survives_200_iterations_spec_12_1_28_9) {
    JitResult r = runAotChecked(R"(
module M;
public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: T): string => x.ToString();
end VB;
public class E<U>: VB<int>
  public constructor() end constructor;
  public override method M(x: int?): string
    if x = null then return "null"; end if;
    return x!.ToString();
  end M;
end E;
public class G<U>: VB<int>
  public constructor() end constructor;
  public override method M(x: int): string => x.ToString();
end G;
public class Program
  public static method Main(): int
    var ok := 0;
    var i := 0;
    while i < 200 do
      var b: VB<int> := new VB<int>();
      if i mod 3 = 1 then b := new E<string>(); end if;
      if i mod 3 = 2 then b := new G<bool>(); end if;
      if b.M(i * 5) = (i * 5).ToString() then ok := ok + 1; end if;
      i := i + 1;
    end while;
    Console.WriteLine(ok.ToString());
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
}
