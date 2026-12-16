// Regression test for issue #10720 — a module whose OWN NAME is a documented
// stdlib type name resolved its own-module qualifier to the STDLIB type, so
// the qualified call was admitted and the statement emitted NOTHING.
//
// SPEC §2.7 rule 2 (v0.361), verbatim:
//
//   "**Otherwise, match the longest dotted prefix of the chain against an
//    imported module's full name** (or the current module's). The remainder
//    then resolves against that module's public declarations, continuing as
//    in rule 1."
//
// SPEC §2.3 (v0.361), verbatim: "All other library modules require explicit
// `import`." — and §2.7 rule 1 finds "local scope, then the enclosing type's
// accessible members …, then the current module's declarations, then
// unambiguous imported bare names …, then import aliases" (the §2.3
// always-available names stand in those rules where an imported bare name
// does). A stdlib type whose home module is NOT imported is in NONE of them:
// it is not an always-available name, and it is not imported.
//
// ⇒ So in `module Path;` the head `Path` is NOT resolved by rule 1 (stdlib
// §7.4's `Path` is a `System.IO` type, and `System.IO` is not among §2.3's
// auto-imported modules), and rule 2 matches the CURRENT MODULE'S OWN NAME:
// the remainder resolves against that module's public declarations.
//
// THE DEFECT (silent acceptance). MEASURED on the base r30-c1 @ `a58e4fade`
// with a fresh `build/bezelc`: `Path.Nope.A()` compiled with exit 0 and the
// #3079 "the argument of this `Console.WriteLine` failed to lower to a value,
// so the whole statement emits nothing" warning — the program PRINTED
// NOTHING and exited 0. A silent wrong program: it loses a line of output
// and reports success.
//
// The compiler resolved the head to the built-in `System.IO.Path` class
// instead — an OVER-APPROXIMATION, since the import is not enforced for it —
// and the chain then resolved against that type, whose member `Nope` it does
// not have; the unknown member was ADMITTED and the statement degraded.
//
// The TYPE position already reads the spec's way (the corpus case
// s2_7_9903: inside `module Path;`, `Path.Nope` names the module's own
// `Nope`). The EXPRESSION position disagreed with it, and the disagreement
// was the silent acceptance above.
//
// The §2.3 ALWAYS-AVAILABLE names keep §2.7 rule 1 — inside `module Math;`,
// `Math.Nope` is REFUSED, because `Math` resolves in rule 1 to the
// always-available class and the rest of the chain resolves against that
// type's members (the corpus case s2_7_9738). That refusal is a
// conformance-corpus case, not a gtest row: it is GREEN on the base.
//
// EVERY row below is RED on the pre-fix compiler (the program printed
// nothing) and GREEN with the fix (the program prints `42` and exits 0).
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The issue's own repro: the module is named `Path` — stdlib §7.4's
// `System.IO.Path` — and declares the public class `Nope` the qualifier
// names. On the base the program printed NOTHING and exited 0.
const char* kOwnModulePathProgram =
    "module Path;\n"
    "public class Nope\n"
    "  public static method A(): int => 42;\n"
    "end Nope;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(Path.Nope.A());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The SIBLING head of the same module: stdlib §7.3's `System.IO.File`. The
// same shape, the same reading — and on the base it printed nothing too.
const char* kOwnModuleFileProgram =
    "module File;\n"
    "public class Nope\n"
    "  public static method A(): int => 42;\n"
    "end Nope;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(File.Nope.A());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The program RAN, printed exactly `42`, and exited 0 — the §2.7 rule 2
// reading: the qualifier is the current module, the remainder is the
// module's own public declaration, and the static call it names runs.
void printed42(const JitResult& r) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "42\n");
}

}  // namespace

// §2.7 rule 2 / §2.3 / stdlib §7.4 (v0.361): the current module's own name
// is the qualifier when the stdlib type it collides with needs an explicit
// import. On the base the program printed NOTHING and exited 0.
BEZEL_TEST(sema_own_module_qualifier_stdlib_type_name_10720,
           own_module_qualifier_resolves_to_the_module_stdlib_7_4) {
    printed42(runAot(kOwnModulePathProgram));
}

// §2.7 rule 2 / §2.3 / stdlib §7.3 (v0.361): the sibling head of the same
// `System.IO` module.
BEZEL_TEST(sema_own_module_qualifier_stdlib_type_name_10720,
           own_module_qualifier_resolves_to_the_module_stdlib_7_3) {
    printed42(runAot(kOwnModuleFileProgram));
}
