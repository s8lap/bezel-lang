// Module -- §14.1 / §2.8.2 / §2.8.3 / #10498 (spec v0.361): a call to a
// METHOD of an imported generic class whose body the importer could not
// reconstruct, with an argument that is not the compiled `int` placeholder,
// is a clean located rejection -- never malformed IR.
//
// THE DEFECT (#10498, MEASURED on r30-c1 @ 78a66ddd7). A public generic class
// whose method BODY names a type the importer's fresh re-parse context cannot
// bind (`new LibB.Box<T>(v)` -- another module's type; a `where T: LibA.Box`
// constraint over another module's type) is not monomorphized importer-side
// (ModuleLoader's #783 soundness gate: no live ast::MethodDecl is attached).
// The only callee is then the defining module's i32-placeholder template
// `bz$Mid.G.1$Gen(ptr, i32)`. The call site passed the instantiation's real
// argument (`ptr` for `string`), and LLVM's verifier aborted the compile with
// an unlocated "Call parameter type does not match function signature!" /
// "IR verification failed". The sema gate (return type) and #2821's layout
// gate (instance storage) cannot see an ARGUMENT: `G<T>` has no field and
// `Gen(v: T): int` returns `int`.
//
// THE RULE. §2.8.2 *No restrictions beyond visibility*: "An implementation
// unable to carry some body shape in its interface format must reject the
// export, or the import, with a diagnostic naming the shape; it must not alter
// the instantiation's semantics." The fix is that decline (CLAUDE.md rule 4),
// the #1943 argument-width gate's twin for a generic CLASS's method.
//
// ORACLE. runAotModules (real multi-module AOT build). Reject rows assert the
// located diagnostic's own wording AND the absence of the verifier text.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

const char* kLibA =
    "module LibA; "
    "public class Box "
    "  private _v: int; "
    "  public constructor(v: int) "
    "    _v := v; "
    "  end constructor; "
    "  public method Val(): int "
    "    return 100 + _v; "
    "  end Val; "
    "end Box;";

const char* kLibB =
    "module LibB; "
    "public class Box<T> "
    "  public constructor(v: T) "
    "  end constructor; "
    "  public method Val(): int "
    "    return 5; "
    "  end Val; "
    "end Box;";

const char* kMid =
    "module Mid; "
    "import LibA; "
    "import LibB; "
    "public class G<T> "
    "  public method Run(): int "
    "    using var x := new LibA.Box(10); "
    "    using var y := new LibB.Box<int>(20); "
    "    return x.Val() + y.Val(); "
    "  end Run; "
    "  public method Gen(v: T): int "
    "    using var z := new LibB.Box<T>(v); "
    "    using var w := new LibA.Box(5); "
    "    return w.Val(); "
    "  end Gen; "
    "end G; "
    "public class Holder<T> where T: LibA.Box "
    "  public method Get(x: T): int "
    "    return x.Val(); "
    "  end Get; "
    "end Holder; "
    "public class Holder2<T> where T: LibB.Box<int> "
    "  public method Get(x: T): int "
    "    return x.Val(); "
    "  end Get; "
    "end Holder2;";

JitResult runApp(const std::string& mainBody) {
    const std::string app =
        "module App; "
        "import Mid; "
        "import LibA; "
        "import LibB; "
        "public class Q "
        "  public static method Main(): int " + mainBody +
        "    return 0; "
        "  end Main; "
        "end Q;";
    return runAotModules({ModuleSource{"LibA", kLibA},
                          ModuleSource{"LibB", kLibB},
                          ModuleSource{"Mid", kMid},
                          ModuleSource{"App", app}},
                         "App");
}

void expectCleanDecline(const JitResult& r, const char* method, int count) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, (std::string("calling `") + method + "` on the imported generic class")
               .c_str()));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, "not yet monomorphized"));
    BEZEL_EXPECT_EQ(bezel::test::diagnosticMessageCount(r, "#10498"), count);
    BEZEL_EXPECT_FALSE(bezel::test::diagnosticMessageContains(
        r, "Call parameter type does not match function signature!"));
    BEZEL_EXPECT_FALSE(
        bezel::test::diagnosticMessageContains(r, "IR verification failed"));
}

}  // namespace

// ROW 1 -- the issue's method-body shape: `Gen(v: T)` constructs another
// module's `LibB.Box<T>`, called at T = string. Base: "IR verification
// failed". Fixed: one located decline naming `Gen`.
BEZEL_TEST(xmod_generic_class_method_unreconstructed_arg_10498,
           body_naming_another_modules_generic_type_declines_cleanly) {
    auto r = runApp(
        "    using var g := new Mid.G<string>(); "
        "    Console.WriteLine($\"{g.Gen(\"q\")}\"); ");
    expectCleanDecline(r, "Gen", 1);
}

// ROW 2 -- the issue's constraint shape: `Holder<T> where T: LibA.Box` called
// with a class argument. Base: "IR verification failed" at `Holder.1$Get`.
BEZEL_TEST(xmod_generic_class_method_unreconstructed_arg_10498,
           constraint_over_another_modules_type_declines_cleanly) {
    auto r = runApp(
        "    using var h := new Mid.Holder<LibA.Box>(); "
        "    using var a := new LibA.Box(1); "
        "    Console.WriteLine($\"{h.Get(a)}\"); ");
    expectCleanDecline(r, "Get", 1);
}

// ROW 3 -- the issue's whole repro program: all three calls are declined,
// each at its own located argument.
BEZEL_TEST(xmod_generic_class_method_unreconstructed_arg_10498,
           issue_repro_every_call_is_declined) {
    auto r = runApp(
        "    using var g := new Mid.G<string>(); "
        "    using var h := new Mid.Holder<LibA.Box>(); "
        "    using var h2 := new Mid.Holder2<LibB.Box<int>>(); "
        "    using var a := new LibA.Box(1); "
        "    using var b := new LibB.Box<int>(2); "
        "    Console.WriteLine($\"{g.Run()} {g.Gen(\"q\")} {h.Get(a)} {h2.Get(b)}\"); ");
    expectCleanDecline(r, "Gen", 3);
}
