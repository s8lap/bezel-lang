// fix #11533 (§22.5, §15.4, §2.5, v0.377): a NAMED argument at an IMPORTED
// constructor binds the parameter it names — in every order, and with a
// COLLECTION LITERAL as the argument's value.
//
// §22.5: "Each supplied argument binds exactly one parameter and each
// parameter is bound by at most one supplied argument ... Every parameter
// that declares no default must be bound, positionally or by name."
// §2.5: a module boundary does not change the program — the same class in
// one module and the same class imported must both compile and print the
// same value.
//
// The defect was in the LOWERING of the named-argument path of
// `lowerNew`'s imported-constructor branch: the argument was lowered with
// `lowerExpr`, which returns null for a COLLECTION LITERAL (§15.4: "A
// collection literal has no standalone type. It is well-typed only in a
// context that provides the target type"). The null made the argument loop
// give up — so the arguments AFTER the literal were never lowered — and the
// "materialize every unfilled formal's default" loop then asked the
// IMPORTER for the default of a formal the call had already FILLED. The
// result was a refusal for a call that named every parameter:
//
//   "call to imported `new C` omits parameter `k`, whose default the
//    dependency's metadata did not carry as a compile-time value"
//
// while the same call POSITIONAL and the same class in ONE module both
// printed 350.
//
// The fix lowers a collection-literal argument against the formal it binds
// to — the same lowering the positional argument loop uses.
//
// ORACLE: runAotModules (the multi-module AOT oracle: the dependency
// compiles to an artifact, the importer compiles against it, the program
// runs). The accept rows assert the program's OUTPUT, so a construction that
// silently kept the default (the §2658 degradation) fails the row.
//
// The controls (the same class in ONE module, and the same imported call
// POSITIONAL) are green on the base by construction — they are the
// comparison the issue itself makes, not rows that pin the fix.

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

// The dependency of every row: a public class with a constructor whose
// SECOND parameter is an `Array<int>`, so a collection literal is the
// natural argument for it.
const char* kLib = R"(
module Lib;
import System;
import System.Collections.Generic;
public class C
  public N: int;
  public constructor(k: int, x: Array<int>) N := k + x.Count; end constructor;
  public method V(): int => N;
end C;
)";

// The importer: it calls the imported constructor and prints what the
// constructor stored — 50 calls, each `k + x.Count` = 5 + 2 = 7.
std::string importer(const std::string& call) {
    return "module M;\n"
           "import System;\n"
           "import System.Collections.Generic;\n"
           "import Lib;\n"
           "public class Program\n"
           "  static method Run(i: int): int\n"
           "    using var c := new C(" + call + "); return c.V();\n"
           "  end Run;\n"
           "  public static method Main(): int\n"
           "    var t := 0;\n"
           "    for var i in 0..<50 do t := t + Run(i); end for;\n"
           "    Console.WriteLine(t);\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

// The shared expectation of the accept rows: the program compiles and prints
// 350 — the value the same program prints with the class in ONE module.
void expectPrinted350(const JitResult& r) {
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "350\n");
}

}  // namespace

// §22.5: the named arguments bind the parameters they NAME, in the order
// they are written — `x` first, `k` second, while the constructor declares
// `k` first.
BEZEL_TEST(imported_ctor_named_arg_11533,
           named_args_out_of_declaration_order_run_spec_22_5) {
    JitResult r = runAotModules({ModuleSource{"Lib", kLib},
                                 ModuleSource{"M", importer("x := [i, 1], k := 5")}},
                                "M");
    expectPrinted350(r);
}

// §22.5: the same call in DECLARATION order — the shape that failed the
// other way round (the second argument's formal was the one reported
// missing).
BEZEL_TEST(imported_ctor_named_arg_11533,
           named_args_in_declaration_order_run_spec_22_5) {
    JitResult r = runAotModules({ModuleSource{"Lib", kLib},
                                 ModuleSource{"M", importer("k := 5, x := [i, 1]")}},
                                "M");
    expectPrinted350(r);
}

// §22.5: a named collection literal with the OTHER parameter left to its
// declared default.
BEZEL_TEST(imported_ctor_named_arg_11533,
           named_collection_literal_with_defaulted_parameter_runs_spec_22_5) {
    const char* lib = R"(
module Lib;
import System;
import System.Collections.Generic;
public class C
  public N: int;
  public constructor(x: Array<int>, k: int := 5) N := k + x.Count; end constructor;
  public method V(): int => N;
end C;
)";
    JitResult r = runAotModules({ModuleSource{"Lib", lib},
                                 ModuleSource{"M", importer("x := [i, 1]")}},
                                "M");
    expectPrinted350(r);
}

// §22.5: three named arguments, one of them a defaulted parameter the call
// omits — the binding and the default fill must agree.
BEZEL_TEST(imported_ctor_named_arg_11533,
           named_args_with_an_omitted_default_run_spec_22_5) {
    const char* lib = R"(
module Lib;
import System;
import System.Collections.Generic;
public class C
  public N: int;
  public constructor(k: int, x: Array<int>, s: string := "z")
    N := k + x.Count;
  end constructor;
  public method V(): int => N;
end C;
)";
    JitResult r = runAotModules(
        {ModuleSource{"Lib", lib},
         ModuleSource{"M", importer("s := \"q\", x := [i, 1], k := 5")}},
        "M");
    expectPrinted350(r);
}

// §22.5 + §22.6: an OVERLOADED imported class — two constructors of the
// same arity. The collection literal cannot target the `string` parameter,
// so the `Array<int>` constructor is the one the call names.
BEZEL_TEST(imported_ctor_named_arg_11533,
           named_collection_literal_selects_the_array_constructor_spec_22_6) {
    const char* lib = R"(
module Lib;
import System;
import System.Collections.Generic;
public class C
  public N: int;
  public constructor(k: int, x: Array<int>) N := k + x.Count; end constructor;
  public constructor(k: int, s: string) N := k + s.Length; end constructor;
  public method V(): int => N;
end C;
)";
    JitResult r = runAotModules(
        {ModuleSource{"Lib", lib},
         ModuleSource{"M", importer("x := [i, 1], k := 5")}},
        "M");
    expectPrinted350(r);
}

// The CONTROLS this fix must not disturb — the same class in ONE module with
// the same named call, and the same IMPORTED class called POSITIONALLY — are
// NOT rows here: both are green on the base, and a green-on-base row pins
// nothing (the owner ruling, 2026-11-12). Both are conformance-corpus
// candidates instead, under `corpus-candidates/` in this lane's probe
// directory: `s22_5_9952.bzl` (the same-module named call — §22.5's binding
// rule, one file) and `s22_5_9951/` (the imported POSITIONAL call — the
// §22.5 binding rule across a module boundary, the corpus's directory form).
