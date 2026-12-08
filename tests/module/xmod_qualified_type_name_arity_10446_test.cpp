// A MODULE-QUALIFIED type name does not select by arity — issue #10446.
//
// §2.2 (v0.361, *Imports / Collisions*): "For this collision rule and the
// shadowing rule below, names are compared together with their generic arity,
// the component §2.8.3 rule 3 adds to a type's identifier, and every
// reference fixes that arity by its type-argument list ... Arity selects among
// the types rule 1 of §2.7 finds for an identifier: a reference resolves to
// the first, in that rule's order, whose arity its type-argument list fixes;
// where none has that arity, it resolves to the first of them and is Appendix
// C.1's arity error."
//
// §2.8.3 rule 3 (v0.361): a type is identified program-wide by "its declaring
// module name, its qualified type name ... and its generic arity" — so a
// module's non-generic `Box` and its generic `Box<T>` are TWO types, and a
// qualified spelling that reaches one of them has to say WHICH.
//
// The UNQUALIFIED spelling already applies that rule: the resolver's
// `checkExprTypeRefArity` reports Appendix C.1's arity error for a reference
// that supplies the wrong number of type arguments, and §22.12's guard reports
// "requires type arguments when accessing its static members" for a bare
// generic type name that reaches its static members.
//
// The QUALIFIED spelling did not. `ExprTC::resolveMemberAccess`'s
// module-prefix arms (the import-alias arm, the single-segment module-name arm
// and the partial-module-path arm) took the FIRST exported type of that NAME
// and dropped the reference's type-argument list, so:
//
//   * `Lib.Box<int>` — the module exports the NON-generic `Box` — reached
//     that `Box`, the arity error of Appendix C.1 went unreported, and the
//     program RAN (exit 7, the non-generic twin's own value);
//   * `Lib.Box` — the module exports the GENERIC `Box<T>` — reached that
//     `Box<T>`, §22.12's guard went unreported, and the program RAN (exit 5,
//     the generic twin's own value).
//
// MEASURED on the base (`r30-c1`, `d12d7ffc9`): both spellings compiled and
// ran. The rows below are the qualified spelling's two arity errors (RED on
// the base) and their CONTROLS — the spellings whose arity MATCHES, which run
// on the base and must keep running: a fix that rejected those would be a
// regression, not a fix.
//
// ⚠ THE ROWS USE STATIC METHODS, NOT STATIC FIELDS. An imported GENERIC
// type's static initializer never runs (the #428 family — #803 / #2291 /
// #6927: `Emitter::emitEnsureStaticInit` emits the cross-module
// `bz$<T>$ensureinit` call only for a NON-generic imported type), so a row
// whose twins carry STATIC FIELDS would measure that separate defect instead
// of this one. That is also why the issue's own repro uses static METHODS.
//
// ⚠ THE ONE-MODULE TWIN CASE IS NOT A ROW HERE. A module that exports BOTH
// `Box` and `Box<T>` is rejected on the base by §11.3's well-formedness rule
// ("a top-level type named `Box` is already declared in this module —
// top-level type names must be unique"), and the fix that makes that module
// legal is #9567's (the one-module half of §2.8.3 rule 3), which is a
// SEPARATE lane's work. The probe pair for that shape is kept under
// `probes/corpus-candidates/` in the lane's scratch, not here: a row that
// cannot go green without another lane's fix is not a row.
//
// The harness is the shared multi-module one (`runAotModules`,
// `tests/support/aot_support.hpp`, #6379): `Lib` is the dependency and `App`
// the entry, and the build order is derived from the two modules' own `import`
// declarations.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>
#include <vector>

namespace bezel::module {

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

// The two arity twins, as SEPARATE modules (a module that declares both is
// #9567's business — see the header). Each declares a static METHOD, so no
// static initializer is involved (see the header's ⚠).
const char* kLibNonGeneric =
    "module Lib; "
    "public class Box "
    "  public static method Val(): int "
    "    return 7; "
    "  end Val; "
    "end Box; ";

const char* kLibGeneric =
    "module Lib; "
    "public class Box<T> "
    "  public static method Val(): int "
    "    return 5; "
    "  end Val; "
    "end Box; ";

// A DOTTED module name, for the partial-path spelling (§2.7 rule 2's longest
// dotted prefix).
const char* kLibSubNonGeneric =
    "module Lib.Sub; "
    "public class Box "
    "  public static method Val(): int "
    "    return 7; "
    "  end Val; "
    "end Box; ";

const char* kLibANonGeneric =
    "module LibA; "
    "public class Box "
    "  public static method Val(): int "
    "    return 7; "
    "  end Val; "
    "end Box; ";

const char* kLibBGeneric =
    "module LibB; "
    "public class Box<T> "
    "  public static method Val(): int "
    "    return 5; "
    "  end Val; "
    "end Box; ";

// The App that imports `Lib` and spells the qualified name.
std::string app(const std::string& importLine, const std::string& body) {
    return "module App; " + importLine +
           "public class Program "
           "  public static method Main(): int " + body +
           "  end Main; "
           "end Program; ";
}

// The 200× loop, so the qualified static-member access is exercised hundreds
// of times under the sanitizer (the neighbouring rows' shape).
const char* kLoop200 =
    "    var n := 0; "
    "    for var i in 0..<200 do n := n + ";

JitResult runLibApp(const std::string& libSrc, const std::string& appSrc) {
    return runAotModules({ModuleSource{"Lib", libSrc},
                          ModuleSource{"App", appSrc}},
                         "App");
}

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") ==
                      std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

// The driver rejected the program before ever executing it, with a REAL
// source location in the message (the synthetic crash / timeout / signal /
// ASan outcomes are pinned at `SourceLocation{}` and never render one).
bool rejectedAtCompileTime(const JitResult& r) {
    return bezel::test::failedAtCompileTimeWithRealLocation(r);
}

bool diagContains(const JitResult& r, const char* sub) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(sub) != std::string::npos) return true;
    return false;
}

}  // namespace

// §2.2 / Appendix C.1: a qualified reference that supplies type arguments
// must supply exactly the declared number. The module exports the
// NON-generic `Box` (arity 0) and the app writes `Lib.Box<int>` — the
// type-argument list fixes arity 1, which no export of that module has, so
// the reference is Appendix C.1's arity error.
//
// BEFORE the fix: the module-prefix arm took the first export of that name
// (the non-generic `Box`), dropped the type-argument list, and the program
// COMPILED and RAN — exit 7, the non-generic twin's own value. AFTER the fix:
// the arity error, and the program does not run at all.
BEZEL_TEST(xmod_qualified_generic_type_name_arity_10446,
           qualified_generic_import_name_with_the_wrong_arity_is_rejected_spec_2_2) {
    JitResult r = runLibApp(
        kLibNonGeneric,
        app("import Lib; ",
            "    return Lib.Box<int>.Val(); "));
    BEZEL_EXPECT_TRUE(rejectedAtCompileTime(r));
    BEZEL_EXPECT_TRUE(diagContains(
        r, "generic-argument count does not match type's generic-parameter count"));
    BEZEL_EXPECT_FALSE(r.ran);
}

// §22.12 / §14.1: a BARE generic type name cannot reach its static members —
// each instantiation has its own static state, so the name must carry its
// type arguments. The module exports the GENERIC `Box<T>` (arity 1) and the
// app writes `Lib.Box` — the reference fixes arity 0, which no export of that
// module has.
//
// BEFORE the fix: the module-prefix arm took the first export of that name
// (the generic `Box<T>`) and the program COMPILED and RAN — exit 5, the
// generic twin's own value. AFTER the fix: §22.12's guard, exactly as the
// UNQUALIFIED spelling reports it.
BEZEL_TEST(xmod_qualified_generic_type_name_arity_10446,
           qualified_generic_import_bare_name_of_a_generic_type_requires_type_arguments_spec_22_12) {
    JitResult r = runLibApp(
        kLibGeneric,
        app("import Lib; ",
            "    return Lib.Box.Val(); "));
    BEZEL_EXPECT_TRUE(rejectedAtCompileTime(r));
    BEZEL_EXPECT_TRUE(diagContains(
        r,
        "generic type `Box` requires type arguments when accessing its "
        "static members"));
    BEZEL_EXPECT_FALSE(r.ran);
}

// §2.2: the IMPORT ALIAS is "an additional qualifier, not a rename"
// (§2.2), so the alias spelling selects by arity exactly as the module-name
// spelling does.
//
// BEFORE the fix: `L.Box<int>` reached the module's non-generic `Box` and the
// program RAN (exit 7).
BEZEL_TEST(xmod_qualified_generic_type_name_arity_10446,
           qualified_generic_import_alias_name_selects_by_arity_spec_2_2) {
    JitResult r = runLibApp(
        kLibNonGeneric,
        app("import Lib as L; ",
            "    return L.Box<int>.Val(); "));
    BEZEL_EXPECT_TRUE(rejectedAtCompileTime(r));
    BEZEL_EXPECT_TRUE(diagContains(
        r, "generic-argument count does not match type's generic-parameter count"));
    BEZEL_EXPECT_FALSE(r.ran);
}

// §2.7 rule 2: the LONGEST dotted prefix of the chain is the one it resolves
// against ("match the longest dotted prefix of the chain against an imported
// module's full name"), so `Lib.Sub.Box<int>` reaches the module `Lib.Sub`'s
// exported types — and selects by arity there too.
//
// BEFORE the fix: `Lib.Sub.Box<int>` reached that module's non-generic `Box`
// and the program RAN (exit 7).
BEZEL_TEST(xmod_qualified_generic_type_name_arity_10446,
           qualified_generic_import_partial_path_name_selects_by_arity_spec_2_2) {
    JitResult r = runAotModules(
        {ModuleSource{"Lib.Sub", kLibSubNonGeneric},
         ModuleSource{"App", app("import Lib.Sub; ",
                                 "    return Lib.Sub.Box<int>.Val(); ")}},
        "App");
    BEZEL_EXPECT_TRUE(rejectedAtCompileTime(r));
    BEZEL_EXPECT_TRUE(diagContains(
        r, "generic-argument count does not match type's generic-parameter count"));
    BEZEL_EXPECT_FALSE(r.ran);
}

// §2.2 / §2.8.3 rule 3: TWO modules exporting the same name at TWO arities
// are two unrelated types ("Two modules each declaring a public type of the
// same name declare two unrelated types"), and each qualified spelling
// reaches its own module's own type — the one whose arity the reference
// fixes.
//
// BEFORE the fix: `LibA.Box<int>` reached LibA's NON-generic `Box` and
// `LibB.Box` reached LibB's GENERIC `Box<T>`; both programs RAN (exit 7 and
// exit 5).
BEZEL_TEST(xmod_qualified_generic_type_name_arity_10446,
           qualified_generic_import_across_two_arities_selects_by_arity_spec_2_2) {
    JitResult r = runAotModules(
        {ModuleSource{"LibA", kLibANonGeneric},
         ModuleSource{"LibB", kLibBGeneric},
         ModuleSource{"App", app("import LibA; import LibB; ",
                                 "    return LibA.Box<int>.Val(); ")}},
        "App");
    BEZEL_EXPECT_TRUE(rejectedAtCompileTime(r));
    BEZEL_EXPECT_TRUE(diagContains(
        r, "generic-argument count does not match type's generic-parameter count"));
    BEZEL_EXPECT_FALSE(r.ran);
}

// CONTROLS — the spellings whose arity MATCHES. These run on the base and
// must keep running: the fix selects by arity, it does not refuse the
// qualified spelling.
//
// 200 calls of the qualified static member under the sanitizer, then the
// total (200 × 5 = 1000) and the exit code 0.
BEZEL_TEST(xmod_qualified_generic_type_name_arity_10446,
           qualified_generic_import_name_with_the_matching_arity_runs_spec_2_2) {
    JitResult r = runLibApp(
        kLibGeneric,
        app("import Lib; ",
            std::string(kLoop200) + "Lib.Box<int>.Val(); end for; "
            "    Console.WriteLine(n.ToString()); "
            "    return n - 1000; "));
    expectClean(r, 0, std::string("1000\n"));
}

// CONTROL — the bare qualified name of a NON-generic exported type (arity 0
// matched): unchanged on the base, unchanged after the fix.
BEZEL_TEST(xmod_qualified_generic_type_name_arity_10446,
           qualified_generic_import_bare_name_of_a_non_generic_type_runs_spec_2_2) {
    JitResult r = runLibApp(
        kLibNonGeneric,
        app("import Lib; ",
            std::string(kLoop200) + "Lib.Box.Val(); end for; "
            "    Console.WriteLine(n.ToString()); "
            "    return n - 1400; "));
    expectClean(r, 0, std::string("1400\n"));
}

}  // namespace bezel::module
