// #10137 x #10115 (stdlib §6.8 / §4.19 / spec §30.14, v0.361): once
// `FrozenArray<T>` is sendable (#10115), it must still cross ONLY on an
// `owned` row.
//
// stdlib §6.8 (v0.361), verbatim: "a plain `arg: A` row and a plain `R`
// result row admit no class type other than `string` and `Type`. ... an
// instantiation at any other class type ... is a **compile error at the call
// site** naming the `owned` row as the remedy ... A `Shared<T>` handle is a
// class and takes the `owned` row too — clone, then move the clone."
// stdlib §4.19 declares `public class FrozenArray<T>`: it is a class.
//
// The three programs are the non-author review rev-m84's probes q23, q02 and
// q24, which the #10115 commit alone ADMITTED (and which leaked every buffer
// under LeakSanitizer: q23 23200 B / 400 allocations, q24 73600 B / 400
// allocations). Each row asserts the §6.8 diagnostic BY TEXT, exactly once,
// at a real location.
//
// RED on the #10115 commit without the #10137 call-site check (the program
// compiles); GREEN with it.
//
// Authority: stdlib §6.8, §4.19, spec §30.14, §28.13 (v0.361).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// rev-m84 q23: a `FrozenArray<int>` on the PLAIN argument row, `move z`, 200x.
const char* kPlainArgMove =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Worker\n"
    "  public static method Run(z: FrozenArray<int>): int\n"
    "    var s := 0;\n"
    "    for var i in 0..<1000 do s := s + z[0]; end for;\n"
    "    return s;\n"
    "  end Run;\n"
    "end Worker;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    var total := 0;\n"
    "    for var i in 0..<200 do\n"
    "      var a := new Array<int>();\n"
    "      a.Add(1);\n"
    "      var z := FrozenArray<int>.From(a);\n"
    "      using var t := Domain.Spawn(Worker.Run, move z);\n"
    "      total := total + await t;\n"
    "    end for;\n"
    "    Console.WriteLine(total);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// rev-m84 q02: a `Shared<FrozenArray<int>>` handle on the PLAIN argument row.
const char* kPlainArgSharedHandle =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Worker\n"
    "  public static method Run(s: Shared<FrozenArray<int>>): int\n"
    "    return 1;\n"
    "  end Run;\n"
    "end Worker;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    var a := new Array<int>();\n"
    "    a.Add(7);\n"
    "    var s := new Shared<FrozenArray<int>>(FrozenArray<int>.From(a));\n"
    "    using var t := Domain.Spawn(Worker.Run, s.Clone());\n"
    "    Console.WriteLine(await t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// rev-m84 q24: a `FrozenArray<int>` on the PLAIN result row, 200x.
const char* kPlainResult =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Worker\n"
    "  public static method Run(n: int): FrozenArray<int>\n"
    "    var a := new Array<int>();\n"
    "    for var i in 0..<64 do a.Add(n + i); end for;\n"
    "    return FrozenArray<int>.From(a);\n"
    "  end Run;\n"
    "end Worker;\n"
    "public class C\n"
    "  public static async method Main(): Task<int>\n"
    "    var total := 0;\n"
    "    for var i in 0..<200 do\n"
    "      using var t := Domain.Spawn(Worker.Run, i);\n"
    "      var z := await t;\n"
    "      total := total + z[63];\n"
    "    end for;\n"
    "    Console.WriteLine(total);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

const char* kArgNotOwned =
    "Domain.Spawn argument is a class type but the entry function does not "
    "take it as `owned`";
const char* kResultNotOwned =
    "Domain.Spawn entry result is a class type but the entry does not return "
    "it as `owned`";

}  // namespace

BEZEL_TEST(frozen_array_spawn_plain_row_10137,
           frozen_array_plain_arg_row_refused_spec_stdlib_6_8) {
    auto r = runAot(kPlainArgMove);
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, kArgNotOwned), 1);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

BEZEL_TEST(frozen_array_spawn_plain_row_10137,
           shared_frozen_array_plain_arg_row_refused_spec_stdlib_6_8) {
    auto r = runAot(kPlainArgSharedHandle);
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, kArgNotOwned), 1);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

BEZEL_TEST(frozen_array_spawn_plain_row_10137,
           frozen_array_plain_result_row_refused_spec_stdlib_6_8) {
    auto r = runAot(kPlainResult);
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, kResultNotOwned), 1);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}
