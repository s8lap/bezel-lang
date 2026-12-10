// A MODULE-QUALIFIED type name in a TYPE position does not check the arity —
// issue #10485.
//
// §2.2 (v0.361, *Imports / Collisions*): "Arity selects among the types rule 1
// of §2.7 finds for an identifier: a reference resolves to the first, in that
// rule's order, whose arity its type-argument list fixes; where none has that
// arity, it resolves to the first of them and is Appendix C.1's arity error."
//
// §14.1 / Appendix C.1 (v0.361): a type reference supplies EXACTLY the declared
// number of type arguments, and the compiler's report for one that does not is
// the ARITY ERROR ("generic-argument count does not match type's
// generic-parameter count") — the text the UNQUALIFIED spelling reports.
//
// §2.8.3 rule 3 (v0.361): a type is identified program-wide by "its declaring
// module name, its qualified type name (including any enclosing-type path,
// §11.6), and its generic arity" — so a module's non-generic `Box` and its
// generic `Box<T>` are TWO types, and a qualified spelling that reaches one of
// them has to say WHICH.
//
// The UNQUALIFIED spelling applies §2.2's rule already: the resolver's
// generic-arity check reports Appendix C.1's arity error for a reference that
// supplies the wrong number of type arguments. The module-QUALIFIED spelling in
// an EXPRESSION position applies it too (#10446, `ad0974c63` —
// `selectExportedTypeByArity` and `checkQualifiedTypeArity` in
// src/sema/ExprTypecheck_Calls.cpp).
//
// The module-QUALIFIED spelling in a TYPE POSITION — a parameter type, a field
// type, a return type, a local's declared type — reported NOTHING:
// `Resolver::resolveNamed`'s import-alias arm and module-prefix arm took the
// FIRST exported type of that NAME and dropped the reference's type-argument
// list, so the reference was admitted and the consumer was built against a
// type whose arity does not match the reference's type-argument list.
//
// MEASURED on the base (`r30-c1`): the dependency's exported signature names
// the imported generic type WITHOUT its type arguments (`b: Lib.Box`, where
// `Lib` exports only `Box<T>`), the reference fixes arity 0 and the referent
// declares arity 1 — and the dependency compiled with NO diagnostic. The
// consumer then ran against a parameter type that is not the argument's type.
//
// The rows below are the TYPE position's two arity errors (RED on the base)
// and the CONTROLS — the spellings whose arity MATCHES, which run on the base
// and must keep running: a fix that rejected those would be a regression, not
// a fix.
//
// ⚠ THE ONE-MODULE TWIN CASE IS NOT A ROW HERE. A module that exports BOTH
// `Box` and `Box<T>` is rejected on the base by §11.3's well-formedness rule
// ("a top-level type named `Box` is already declared in this module"), and the
// fix that makes that module legal is #9567's (the one-module half of §2.8.3
// rule 3), which is a SEPARATE lane's work. The probe pair for that shape is
// kept under `probes/corpus-candidates/` in the lane's scratch, not here: a row
// that cannot go green without another lane's fix is not a row.
//
// The harness is the shared multi-module one (`runAotModules`,
// `tests/support/aot_support.hpp`, #6379); the build order is derived from the
// modules' own `import` declarations.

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

// The dependency: ONE exported type, and it is GENERIC — so every qualified
// spelling of it fixes an arity the module has no export at.
const char* kLibGeneric =
    "module Lib; "
    "public class Box<T> "
    "  public constructor(v: T) "
    "  end constructor; "
    "  public method Val(): int "
    "    return 5; "
    "  end Val; "
    "end Box; ";

// The dependency whose exported signature names the imported generic type
// WITHOUT its type arguments: the reference fixes arity 0, the referent
// declares arity 1 — TOO FEW type arguments.
//
// This is the issue's literal repro shape (§2.2 / Appendix C.1).
const char* kMidTooFew =
    "module Mid; "
    "import Lib; "
    "public class P "
    "  public static method Take(b: Lib.Box): int "
    "    return b.Val(); "
    "  end Take; "
    "end P; ";

// The same shape with TOO MANY type arguments: the reference fixes arity 2, the
// referent declares arity 1.
const char* kMidTooMany =
    "module Mid; "
    "import Lib; "
    "public class P "
    "  public static method Take(b: Lib.Box<int, string>): int "
    "    return 1; "
    "  end Take; "
    "end P; ";

// The same shape through an IMPORT ALIAS: §2.2 says an alias is "an
// additional qualifier, not a rename", so the alias spelling selects by arity
// exactly as the module-name spelling does.
const char* kMidAlias =
    "module Mid; "
    "import Lib as L; "
    "public class P "
    "  public static method Take(b: L.Box): int "
    "    return b.Val(); "
    "  end Take; "
    "end P; ";

// The CONTROL's dependency: the qualified name in a type position whose arity
// MATCHES the referent's (`Lib.Box<int>` reaches `Box<T>`).
const char* kMidMatching =
    "module Mid; "
    "import Lib; "
    "public class P "
    "  public static method Take(b: Lib.Box<int>): int "
    "    return b.Val(); "
    "  end Take; "
    "end P; ";

// The consumer: it names the imported type ITSELF and calls the dependency's
// method, so the reference's own arity is checked against the argument's.
//
// ⚠ The 200× loop is the neighbouring rows' shape (`assertNoLeak` over a
// loop), and it is the one check a conformance-corpus case cannot express.
const char* kApp =
    "module App; "
    "import Mid; "
    "import Lib; "
    "public class Q "
    "  public static method Main(): int "
    "    var n := 0; "
    "    for var i in 0..<200 do "
    "      n := n + Mid.P.Take(new Lib.Box<int>(0)); "
    "    end for; "
    "    Console.WriteLine(n.ToString()); "
    "    return n - 1000; "
    "  end Main; "
    "end Q; ";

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

// The dependency's own compile is what fails: the harness reports the
// dependency's diagnostics through the entry's diagnostic channel.
JitResult runLibMidApp(const std::string& midSrc) {
    return runAotModules({ModuleSource{"Lib", kLibGeneric},
                          ModuleSource{"Mid", midSrc},
                          ModuleSource{"App", kApp}},
                         "App");
}

}  // namespace

// §2.2 / §14.1 / Appendix C.1: a qualified reference in a TYPE position that
// supplies TOO FEW type arguments is the arity error. The module exports only
// the GENERIC `Box<T>` (arity 1) and the dependency's parameter type spells it
// `Lib.Box` — the reference fixes arity 0, which no export of that module has.
//
// BEFORE the fix: the module-prefix arm took the first export of that name
// (the generic `Box<T>`), dropped the type-argument list, and the dependency
// compiled with NO diagnostic. AFTER the fix: Appendix C.1's arity error, with
// the SAME text the unqualified spelling reports, and the program does not run
// at all.
BEZEL_TEST(xmod_qualified_type_position_arity_10485,
           qualified_type_position_with_too_few_type_arguments_is_rejected_spec_2_2) {
    JitResult r = runLibMidApp(kMidTooFew);
    BEZEL_EXPECT_TRUE(rejectedAtCompileTime(r));
    BEZEL_EXPECT_TRUE(diagContains(
        r, "generic-argument count does not match type's generic-parameter count"));
    BEZEL_EXPECT_FALSE(r.ran);
}

// §2.2 / §14.1 / Appendix C.1: the same rule for TOO MANY type arguments —
// `Lib.Box<int, string>` against the referent's one generic parameter.
//
// BEFORE the fix: the same arm dropped the type-argument list and the
// dependency compiled with NO diagnostic. AFTER the fix: the arity error.
BEZEL_TEST(xmod_qualified_type_position_arity_10485,
           qualified_type_position_with_too_many_type_arguments_is_rejected_spec_2_2) {
    JitResult r = runLibMidApp(kMidTooMany);
    BEZEL_EXPECT_TRUE(rejectedAtCompileTime(r));
    BEZEL_EXPECT_TRUE(diagContains(
        r, "generic-argument count does not match type's generic-parameter count"));
    BEZEL_EXPECT_FALSE(r.ran);
}

// §2.2: an import ALIAS is "an additional qualifier, not a rename", so the
// alias spelling owes the same §2.2 arity selection the module-name spelling
// owes.
//
// BEFORE the fix: the import-alias arm took the first export of that name
// (the generic `Box<T>`) and the dependency compiled with NO diagnostic.
BEZEL_TEST(xmod_qualified_type_position_arity_10485,
           qualified_type_position_through_an_import_alias_is_rejected_spec_2_2) {
    JitResult r = runLibMidApp(kMidAlias);
    BEZEL_EXPECT_TRUE(rejectedAtCompileTime(r));
    BEZEL_EXPECT_TRUE(diagContains(
        r, "generic-argument count does not match type's generic-parameter count"));
    BEZEL_EXPECT_FALSE(r.ran);
}

// CONTROL — the qualified name in a TYPE position whose arity MATCHES the
// referent's (`Lib.Box<int>` reaches `Box<T>`). This runs on the base and must
// keep running: the fix selects by arity, it does not refuse the qualified
// spelling.
//
// It is a BOUNDARY CONTROL, not a pin: it is the check a conformance-corpus
// case cannot express (LeakSanitizer over a 200-iteration loop), and it is RED
// under the plausible wrong fix this commit names — an arity check that
// compares the reference's arity against the WRONG referent (the first export
// of that name) and so rejects the matching spelling too.
BEZEL_TEST(xmod_qualified_type_position_arity_10485,
           qualified_type_position_with_the_matching_arity_runs_spec_2_2) {
    JitResult r = runLibMidApp(kMidMatching);
    expectClean(r, 0, std::string("1000\n"));
}

}  // namespace bezel::module
