// Regression rows for the second F6 fix-forward (#2349, the `Json` / `Binary`
// one-shot facades), from the non-author review r43-rev-c116-f6-ff1 (probe
// n8). Each row is RED on the first fix-forward's tip 6eda0771e and GREEN with
// this fix. The frozen milestone rows stay in
// json_binary_facade_spec_2_15_test.cpp; the first fix-forward's rows are in
// json_binary_facade_ff1_2349_test.cpp.
//
// Normative source: language spec v0.360 section 2.3, the auto-imported
// `System` row (which lists `ISerializable` and `IDeserializable`) and "every
// other always-available name may be shadowed by local declarations under
// the normal name-resolution rules".

#include <string>

#include "support/aot_support.hpp"   // runAot
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

// ===========================================================================
// The facade prelude is prepended into the user's unit. The first
// fix-forward pinned its agent and buffer type names to the built-ins, but
// not the `where T: ISerializable` / `where T: IDeserializable` bounds, which
// still resolved in the USER's scope. A user interface of either name then
// became the prelude's bound, and a program that never names the facade
// stopped compiling, with errors at prelude lines reported against the
// user's file. Spec §2.3, v0.360.
// ===========================================================================

// Review probe n8: a user `interface ISerializable`, implemented by a user
// class, beside `import System.Serialization;`, with no facade use. It
// compiles and runs exactly as it does without the facade.
BEZEL_TEST(codegen_json_binary_facade_ff2_2349, user_iserializable_interface_does_not_capture_facade_prelude_bound_spec_2_3) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public interface ISerializable
  method Foo(): int;
end ISerializable;

public class K: ISerializable
  public method Foo(): int => 4;
end K;

public class Program
  public static method Main()
    using var k := new K();
    Console.WriteLine(k.Foo());
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("4\n"));
}

// The `IDeserializable` twin: a user `interface IDeserializable` beside the
// import, used as a parameter type, with no facade use. (No user class
// declares it: a class that does is refused on the base for a separate,
// pre-existing reason; see the handback.)
BEZEL_TEST(codegen_json_binary_facade_ff2_2349, user_ideserializable_interface_does_not_capture_facade_prelude_bound_spec_2_3) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public interface IDeserializable
  method Foo(): int;
end IDeserializable;

public class Program
  public static method Pick(x: IDeserializable?): int
    if x = null then return 5; end;
    return x.Foo();
  end Pick;
  public static method Main()
    Console.WriteLine(Pick(null));
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("5\n"));
}
