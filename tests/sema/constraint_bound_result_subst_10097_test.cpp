// Sema — #10097 / §14.2 *Interface conformance* (v0.361), §7.5 rule 2.
// Follow-up of #10064 and #10063.
//
// THE DEFECT. The RESULT of a call through a bare type-parameter receiver
// whose bound is a GENERIC interface kept the interface's own type parameter:
//
//     public interface IB<U>  method Get(v: U): U;  end IB;
//     static method D<E>(e: E): int where E: IB<int>
//       var s := e.Get(2);
//       return s * 100;     // operator `*` is not defined for type `?`
//     end D;
//
// `typeCall`'s result substitution (`substituteMemberType`) reads the
// receiver's generic arguments, and a bare `E` has none, so nothing applied
// the bound's arguments to the result the way `formalTypeAtReceiver` applies
// them to the formals. Reached through an EXTENDED interface
// (`interface IB: IA<int>`, `where T: IB`) the same hole ADMITTED
// `var s: string := e.Get(1)` and gave `e.Get(1).ToString()` a bogus
// "member `ToString` on `U`" diagnostic.
//
// THE RULE. §14.2 (v0.361): "Inside the generic body, T's surface includes
// IFoo's members" — at the bound's own type arguments, so `IB<int>.Get` is
// `Get(v: int): int`, and an inherited `IA<int>.Get` reached through
// `IB: IA<int>` is `Get(n: int): int`. §7.5 rule 2: "`x?.M` resolves `M` as
// `x.M` does".
//
// ORACLE. `runAot` (and `runAotModules` for the imported bound). Every
// admitted row asserts the exit code and EXACT stdout; the rejected row
// asserts the specific §5.1 initializer diagnostic.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAot;

namespace {
void ran(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// `IA<U>` extended by `IB` at `int`, and a class implementing both members.
const char* kExtended =
    "public interface IA<U>  method Get(n: U): U;  end IA; "
    "public interface IB: IA<int>  method Get(s: string): string;  end IB; "
    "public class Impl: IB "
    "  public constructor() end constructor; "
    "  public method Get(n: int): int return n + 41; end Get; "
    "  public method Get(s: string): string return s + \"!\"; end Get; "
    "end Impl; ";

std::string extendedProg(const std::string& body) {
    return std::string("module M10097; ") + kExtended +
           "public class Prog "
           "  static method D<T>(e: T): string where T: IB " + body +
           "  end D; "
           "  public static method Main() "
           "    using var a := new Impl(); "
           "    Console.WriteLine(D<Impl>(a)); "
           "  end Main; "
           "end Prog;";
}
}  // namespace

// THE ISSUE'S OWN REPRO. `e.Get(2)` is an `int` under `where E: IB<int>`.
// MEASURED pre-fix (r30-c1): REJECTED — "operator `*` is not defined for
// type `?` (§25)".
BEZEL_TEST(constraint_bound_result_subst_10097, result_has_the_bounds_argument_spec_14_2) {
    ran(runAot("module M10097; "
               "public interface IB<U>  method Get(v: U): U;  end IB; "
               "public class Impl: IB<int> "
               "  public constructor() end constructor; "
               "  public method Get(v: int): int return v + 1; end Get; "
               "end Impl; "
               "public class Prog "
               "  static method D<E>(e: E): int where E: IB<int> "
               "    var s := e.Get(2); "
               "    return s * 100; "
               "  end D; "
               "  public static method Main() "
               "    using var a := new Impl(); "
               "    Console.WriteLine(D<Impl>(a)); "
               "  end Main; "
               "end Prog;"),
        "300\n");
}

// The extended-interface route: the inherited `IA<int>.Get` returns `int`,
// so initializing a `string` from it is a §5.1 error.
// MEASURED pre-fix (r30-c1): ADMITTED (the result was the bare `U`).
BEZEL_TEST(constraint_bound_result_subst_10097, inherited_result_rejects_wrong_target_spec_14_2) {
    JitResult r = runAot(extendedProg(
        "var s: string := e.Get(1); return s;"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "the initializer for `s` has a type that is not implicitly "
           "convertible to the target type (§5.1)"));
}

// The directly declared bound `where T: IA<int>`: the result is an `int`, so
// the same `string` initializer is a §5.1 error.
// MEASURED pre-fix (r30-c1): ADMITTED.
BEZEL_TEST(constraint_bound_result_subst_10097, direct_bound_result_rejects_wrong_target_spec_14_2) {
    JitResult r = runAot(
        "module M10097; "
        "public interface IA<U>  method Get(n: U): U;  end IA; "
        "public class Prog "
        "  static method D<T>(e: T): string where T: IA<int> "
        "    var s: string := e.Get(1); "
        "    return s; "
        "  end D; "
        "  public static method Main() "
        "  end Main; "
        "end Prog;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "the initializer for `s` has a type that is not implicitly "
           "convertible to the target type (§5.1)"));
}

// The extended-interface route: the inherited result is an `int`, so its
// `ToString()` is admitted and runs.
// MEASURED pre-fix (r30-c1): REJECTED — "member `ToString` on `U` ... is not
// yet implemented by this compiler for this receiver (tracked #2457)".
BEZEL_TEST(constraint_bound_result_subst_10097, inherited_result_tostring_runs_spec_14_2) {
    ran(runAot(extendedProg(
            "return e.Get(1).ToString() + e.Get(\"x\");")),
        "42x!\n");
}

// §7.5 rule 2: the `?.` spelling's result is substituted the same way.
// MEASURED pre-fix (r30-c1): REJECTED — the same "`ToString` on `U`"
// diagnostic.
BEZEL_TEST(constraint_bound_result_subst_10097, nullcond_inherited_result_spec_7_5) {
    ran(runAot(extendedProg("return (e?.Get(1) ?? 0).ToString();")),
        "42\n");
}

// An IMPORTED generic interface as the bound (the imported-method arm of
// `typeCall`). MEASURED pre-fix (r30-c1): REJECTED — "operator `*` is not
// defined for type `?` (§25)".
BEZEL_TEST(constraint_bound_result_subst_10097, imported_bound_result_spec_14_2) {
    std::vector<bezel::test::ModuleSource> mods;
    mods.push_back({"Lib",
                    "module Lib; "
                    "public interface IB<U>  method Get(v: U): U;  end IB;"});
    mods.push_back({"App",
                    "module App; "
                    "import Lib as l; "
                    "public class Impl: l.IB<int> "
                    "  public constructor() end constructor; "
                    "  public method Get(v: int): int return v + 1; end Get; "
                    "end Impl; "
                    "public class Prog "
                    "  static method D<E>(e: E): int where E: l.IB<int> "
                    "    var s := e.Get(2); "
                    "    return s * 100; "
                    "  end D; "
                    "  public static method Main() "
                    "    using var a := new Impl(); "
                    "    Console.WriteLine(D<Impl>(a)); "
                    "  end Main; "
                    "end Prog;"});
    ran(bezel::test::runAotModules(mods, "App"), "300\n");
}
