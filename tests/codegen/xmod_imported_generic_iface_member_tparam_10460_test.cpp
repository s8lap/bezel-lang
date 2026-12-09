// Codegen — #10460: §11.2 *Generic members*, §14.2 *Type-parameter bounds*,
// §5.1, §1.x (v0.361).
//
// THE DEFECT. An IMPORTED generic interface's member signature is type-checked
// with the interface's OWN type parameter still unsubstituted. The IMPORTED
// argument-check path (`ExprTC::checkImportedCallArity`) applied only the
// receiver CLASS's own generic params (`substituteMemberType`) and the
// call-site's explicit type arguments — never the §14.2 BOUND substitution the
// LOCAL path (`checkArgsAgainstParams`'s value arm) applies. So the
// interface's own `T` reached `checkAssignable` as a bare, declaration-less
// parameter whose only identity is its SPELLING, and `checkAssignable`'s
// two-type-parameter arm compares the two sides BY SPELLING (§5.1's identity
// row is decided on the name). The interface's `T` was therefore matched
// against the CALLER's own same-named `T`, and the call was rejected:
//
//   the call to `Get`: argument 1 has a type that is not implicitly
//   convertible to the target type (§5.1): the type parameter `A` is not
//   implicitly convertible to the type parameter `T`
//
// MEASURED on r30-c1 (`build/bezelc`, two modules): the literal repro
// `DT<T, A>(e: T, a: A): A where T: IGet<A> { return e.Get(a); }` was REJECTED
// across the boundary, while the character-identical ONE-module program
// compiled clean and printed `t`, and the RENAMED cross-module twin
// (`IGet<U>` / `DT<T, A>`) compiled and ran. The name collision was the whole
// trigger.
//
// THE FIX. The imported path now runs the same §14.2 bound substitution the
// local path runs, on the same imported formal, BEFORE `checkAssignable`. The
// map is built by `constraintReceiverSubst` from the bound's own arguments,
// PAIRED BY POSITION with the DECLARING interface's type parameters — never by
// looking a name up in the caller's scope — so the caller's same-named `T`
// cannot capture the interface's `T`.
//
// SPELLINGS. `captured` = the interface's parameter is spelled `T` and the
// caller owns a same-named `T` (the defect's trigger). `swapped` = a
// two-parameter interface `IPair<A, T>` used from `F<T, A>` — the names are
// SWAPPED relative to the caller, so the positionally-paired substitution and
// a spelling lookup disagree. `class_member` = the same capture on an
// IMPORTED generic CLASS's member.
//
// ORACLE. `runAotModules`; exact stdout, no leak.

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAot;

namespace {

// The two-module oracle: compile `Lib` and `App` into separate artifacts and
// link `App` against `Lib`, exactly as `bezelc --import` does.
JitResult runTwoModule(const std::string& lib, const std::string& app) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib", lib});
    mods.push_back({"App", app});
    return bezel::test::runAotModules(mods, "App");
}

void expectOut(const std::string& lib, const std::string& app,
               const std::string& want) {
    JitResult r = runTwoModule(lib, app);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, want);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "ERROR: AddressSanitizer") == false);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "ERROR: LeakSanitizer") == false);
}

// The exporting module. `IGet<T>` is the generic interface whose member
// signature the defect mishandled; `GB<A>` is its witness class.
const char* kLibCaptured = R"BZ(module Lib;
public interface IGet<T>
  method Get(x: T): T;
end IGet;
public class GB<A>: IGet<A>
  public constructor() end constructor;
  public method Get(x: A): A
    return x;
  end Get;
end GB;
)BZ";

// The importing module. The caller's own type parameter is spelled `T` — the
// SAME name the interface's parameter uses — which is what the defect's
// spelling-based comparison latched onto.
const char* kAppCaptured = R"BZ(module App;
import Lib;
public class Prog
  static method DT<T, A>(e: T, a: A): A where T: IGet<A>
    return e.Get(a);
  end DT;
  public static method Main()
    Console.WriteLine(DT<Lib.GB<string>, string>(new Lib.GB<string>(), "t"));
  end Main;
end Prog;
)BZ";

}  // namespace

// #10460 literal repro: an IMPORTED generic interface's member whose own `T`
// is captured by the caller's same-named `T`.
//
// MEASURED pre-fix (r30-c1): REJECTED across the module boundary with
// "the call to `Get`: argument 1 has a type that is not implicitly convertible
// to the target type (§5.1): the type parameter `A` is not implicitly
// convertible to the type parameter `T`". The character-identical ONE-module
// program compiled clean and printed `t`.
BEZEL_TEST(xmod_imported_generic_iface_member_tparam_10460,
           issue_10460_literal_repro_spec_11_2) {
    expectOut(kLibCaptured, kAppCaptured, "t\n");
}

// The capture with the names SWAPPED relative to the caller: the interface
// declares `IPair<A, T>` while the caller declares `F<T, A>`, so the
// interface's `T` sits at the position the caller's `A` occupies. A
// spelling-keyed lookup pairs the interface's `T` with the caller's `T`; the
// §14.2 positional pairing pairs it with the bound's argument.
//
// MEASURED pre-fix (r30-c1): REJECTED with the same §5.1 two-type-parameter
// diagnostic as the literal repro.
BEZEL_TEST(xmod_imported_generic_iface_member_tparam_10460,
           swapped_names_two_parameter_interface_spec_11_2) {
    const char* lib = R"BZ(module Lib;
public interface IPair<A, T>
  method Get(x: T): T;
end IPair;
public class PB<A, T>: IPair<A, T>
  public constructor() end constructor;
  public method Get(x: T): T
    return x;
  end Get;
end PB;
)BZ";
    const char* app = R"BZ(module App;
import Lib;
public class Prog
  static method F<T, A>(e: T, a: A): A where T: IPair<A, A>
    return e.Get(a);
  end F;
  public static method Main()
    Console.WriteLine(F<Lib.PB<string, string>, string>(new Lib.PB<string, string>(), "t"));
  end Main;
end Prog;
)BZ";
    expectOut(lib, app, "t\n");
}

// The same capture on an IMPORTED generic CLASS's member: the class `GC<T>`'s
// method parameter is the class's own `T`, and the caller owns a same-named
// `T`.
//
// The class's member body names a sibling type, so the importer RE-PARSES and
// attaches the body (`parseAndAttachMethodBody`) — which is the mechanism that
// makes the class path reach the imported argument check at all. A class whose
// body touches only its own members takes the local path and is unaffected.
//
// MEASURED pre-fix (r30-c1): REJECTED with the same §5.1 two-type-parameter
// diagnostic as the literal repro.
BEZEL_TEST(xmod_imported_generic_iface_member_tparam_10460,
           generic_class_member_spec_14_2) {
    const char* lib = R"BZ(module Lib;
public class Pub
  public static method One(): string
    return "h";
  end One;
end Pub;
public class GC<T>
  public constructor() end constructor;
  public method Get(x: T): T
    var s := Pub.One();
    return x;
  end Get;
end GC;
)BZ";
    const char* app = R"BZ(module App;
import Lib;
public class Prog
  static method DC<T, A>(e: T, a: A): A where T: GC<A>
    return e.Get(a);
  end DC;
  public static method Main()
    Console.WriteLine(DC<Lib.GC<int>, int>(new Lib.GC<int>(), 7));
  end Main;
end Prog;
)BZ";
    expectOut(lib, app, "7\n");
}
