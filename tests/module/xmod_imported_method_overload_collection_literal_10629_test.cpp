// fix #10629 (§15.4 *Collection literals* / §22.6 *Implicit conversions and
// tie-breaking*, v0.362): the IMPORTED twin of the local defect — an
// IMPORTED class's overloaded METHOD set, called with a COLLECTION LITERAL,
// picked a candidate whose parameter cannot admit the literal, and the call
// was REJECTED by §15.4's own "cannot target" diagnostic.
//
// THE DEFECT (MEASURED on r30-c1 @ 0170a3717, two modules: a real
// `bezelc -c lib.bzl` + `bezelc --import lib.o main.bzl`):
//
//   // lib.bzl
//   module LibM;
//   public class Ops
//     public method F(xs: Array<int>, k: int := 10): int
//       return xs.Count + k;
//     end F;
//     public method F(name: string): int
//       return name.Length;
//     end F;
//   end Ops;
//
//   // main.bzl
//   o.F([5, 6])
//
//   base: "a collection literal `[...]` cannot target the imported parameter
//          type here — §15.4 admits only a concrete collection target ...";
//   fix:  the program prints `12` (`xs.Count + k` = 2 + 10).
//
// §2.8.3 rule 4: "the program must type the same way whichever artifact
// declared the type" — so the local and the imported spellings must agree,
// and both must agree with the §22.6 ranking. The imported candidate's
// formal type travels by NAME (§2.8.3's wire), and §15.4's target list is
// read by that name (fix #10611 made
// `isCollectionLiteralAdmissibleTarget` read the head through `headName()`,
// which falls back to the imported name).
//
// ORACLE. `runAotModules` / `runAotModulesChecked` (the multi-module AOT
// oracles, #6379): the library is compiled to an object and the importer is
// compiled against it, exactly as `bezelc -c` + `bezelc --import` do.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;
using bezel::test::runAotModulesChecked;

namespace {

// The issue's library: an overloaded METHOD set whose collection-taking
// candidate carries a §22.5 DEFAULTED parameter (so its arity is 2 and the
// exact-arity tier picks the string candidate) and whose string candidate
// cannot admit a collection literal at all.
const char* kLib =
    "module LibM; "
    "public class Ops "
    "  public method F(xs: Array<int>, k: int := 10): int "
    "    return xs.Count + k; "
    "  end F; "
    "  public method F(name: string): int "
    "    return name.Length; "
    "  end F; "
    "end Ops;";

// The same class with the two candidates DECLARED IN THE OPPOSITE ORDER —
// §22.6's ranking must not depend on the declaration order.
const char* kLibReversed =
    "module LibM; "
    "public class Ops "
    "  public method F(name: string): int "
    "    return name.Length; "
    "  end F; "
    "  public method F(xs: Array<int>, k: int := 10): int "
    "    return xs.Count + k; "
    "  end F; "
    "end Ops;";

std::string appSource(const std::string& body) {
    return "module App; import System; import LibM; "
           "public class Program "
           "  public static method Main(): int " + body +
           "    return 0; "
           "  end Main; "
           "end Program;";
}

JitResult runImported(const std::string& body, bool reversed = false) {
    return runAotModules({ModuleSource{"LibM", reversed ? kLibReversed : kLib},
                           ModuleSource{"App", appSource(body)}},
                         "App");
}

// The program ran to completion: it compiled, it exited normally with the
// program's own exit code, and it printed EXACTLY the expected output.
void expectRan(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// §15.4 / §22.6 (v0.362), #10629's own repro, across the module boundary: the
// IMPORTED overloaded method set, called with a collection literal. The
// candidate whose parameter admits the literal is the call's method.
//
// RED on the base: the call was rejected with §15.4's "a collection literal
// `[...]` cannot target the imported parameter type here" and the program
// never ran.
BEZEL_TEST(xmod_imported_method_overload_collection_literal_10629,
           imported_method_overload_binds_the_admitting_candidate) {
    const JitResult r = runImported(
        "var o := new LibM.Ops(); Console.WriteLine(o.F([5, 6]).ToString()); ");
    expectRan(r, 0, "12\n");
}

// The same, with the two candidates declared in the OPPOSITE order: §22.6's
// ranking must not depend on the declaration order.
//
// RED on the base: the same §15.4 rejection.
BEZEL_TEST(xmod_imported_method_overload_collection_literal_10629,
           imported_method_overload_reversed_declaration_order) {
    const JitResult r = runImported(
        "var o := new LibM.Ops(); Console.WriteLine(o.F([5, 6]).ToString()); ",
        /*reversed=*/true);
    expectRan(r, 0, "12\n");
}

// The leak row: 200 calls of the imported overloaded method with a collection
// literal. Each call materializes a fresh collection for the borrowing
// formal (§28.3 *Unbound owned temporaries*); the caller owns it and must
// release it exactly once — under LeakSanitizer a missing release is a leak
// and a double release is an AddressSanitizer report.
//
// RED on the base: the call was rejected, so the program never ran.
BEZEL_TEST(xmod_imported_method_overload_collection_literal_10629,
           imported_method_overload_loop_200_leak_checked) {
    const JitResult r = runAotModulesChecked(
        {ModuleSource{"LibM", kLib},
         ModuleSource{"App", appSource(
             "var o := new LibM.Ops(); "
             "var s := 0; "
             "for var i in 0..<200 do s := s + o.F([5, 6]); end; "
             "Console.WriteLine(\"sum=\" + s.ToString()); ")}},
        "App");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    expectRan(r, 0, "sum=2400\n");
}
