// Regression rows for the F6 fix-forward (#2349, the `Json` / `Binary` one-shot
// facades): one row group per defect the non-author review of the F6
// implementation found (review r43-rev-c107-f6-impl, probes p1c/p1d, o5,
// c4a/c4c, k). Each row is RED on the F6 implementation tip a1444e43b and
// GREEN with its fix. The frozen milestone rows stay in
// json_binary_facade_spec_2_15_test.cpp.
//
// Normative sources: stdlib v0.360 section 2.14 (the recognized `Deserialize`
// factory shapes) and section 2.15 (the facades, "Ownership at the facade":
// "The results are fresh productions"); language spec v0.360 section 2.2
// (a local declaration shadows an imported name), section 12.1 (virtual
// dispatch) and section 28.3 (borrows), section 28.9 (runtime-managed types).

#include <string>

#include "support/aot_result_asserts.hpp"   // diagnosticMessageContains / failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"   // runAot / runAotChecked
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

// ===========================================================================
// Defect 1: the freshness predicate's FORWARDING arm read one body for a
// dynamically dispatched method. A record returned through a virtual
// forwarder, or a static forwarder to a virtual method, was judged a fresh
// production, so the caller released a string an override only BORROWED from
// its own field (heap-use-after-free). Spec §12.1 (an `override` replaces the
// body that runs), §28.3 (a borrowed field is not the caller's to release),
// §28.9, v0.360.
// ===========================================================================

// A virtual forwarder `Make(n) => Base.Mk(n)` (Mk mints) whose override
// borrows `_name`: the caller must not release the override's payload.
BEZEL_TEST(codegen_json_binary_facade_ff1_2349, virtual_forwarder_override_borrowing_field_no_uaf_spec_12_1_28_3) {
    JitResult r = runAotChecked(R"BZ(module M;

public record P(Name: string, Age: int);

public class Base
  public static method Mk(n: int): P => new P("base" + n.ToString(), n);
  public virtual method Make(n: int): P => Base.Mk(n);
end Base;

public class Derived: Base
  private _name: string;
  public constructor(n: int)
    _name := "stored" + n.ToString();
  end constructor;
  public override method Make(n: int): P => new P(_name, n);
end Derived;

public class Program
  public static method Use(b: Base, i: int): int
    var p := b.Make(i);
    return p.Name.Length;
  end Use;
  public static method Main()
    var total := 0;
    for var i in 0..<200 do
      using var d := new Derived(i);
      total := total + Program.Use(d, i);
      total := total + Program.Use(d, i);
    end;
    Console.WriteLine(total);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("3380\n"));
}

// A STATIC forwarder `Fwd(b, n) => b.Make(n)` to a virtual method whose base
// body mints but whose override borrows `_name`.
BEZEL_TEST(codegen_json_binary_facade_ff1_2349, static_forwarder_to_virtual_override_no_uaf_spec_12_1_28_3) {
    JitResult r = runAotChecked(R"BZ(module M;

public record P(Name: string, Age: int);

public class Base
  public virtual method Make(n: int): P => new P("base" + n.ToString(), n);
end Base;

public class Derived: Base
  private _name: string;
  public constructor(n: int)
    _name := "stored" + n.ToString();
  end constructor;
  public override method Make(n: int): P => new P(_name, n);
end Derived;

public class F
  public static method Fwd(b: Base, n: int): P => b.Make(n);
end F;

public class Program
  public static method Use(b: Base, i: int): int
    var p := F.Fwd(b, i);
    return p.Name.Length;
  end Use;
  public static method Main()
    var total := 0;
    for var i in 0..<200 do
      using var d := new Derived(i);
      total := total + Program.Use(d, i);
      total := total + Program.Use(d, i);
    end;
    Console.WriteLine(total);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("3380\n"));
}
