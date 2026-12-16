// fix #7647 / §22.12 rule 1 / §22.13 (v0.361): a type that declares BOTH a
// static field initializer and a `static constructor` ran the FIELD
// INITIALIZER TWICE.
//
// Spec §22.12 rule 1 (v0.361): "Lazy static initialization is
// runtime-synchronized: a type's static initializer runs exactly once
// process-wide; a domain touching a type mid-initialization by another domain
// blocks until initialization completes (or observes the failed state,
// §22.7). Exit disposal order (§22.13) is therefore well-defined: the runtime
// records the single global initialization order."
//
// Spec §22.13 (v0.361): "Once initialization begins for a type, all of its
// static fields are initialized before any of its methods can run on behalf of
// an outside observer: the type's own static initialization — its static field
// initializers and the code they call, which execute while later fields may
// still be unassigned ... — is ordinary self-execution, not an outside
// observation. The static constructor, if any, runs after all static field
// initializers complete."
//
// THE DEFECT.  The synthesized field-initializer function (`bz$<T>$sfinit`)
// and the user-written static constructor (`bz$<T>$cctor`) BOTH carried the
// field-initializer stores, and `emitEnsureInitFns` runs the sfinit and THEN
// the cctor — so the initializer ran twice for one type, and its side effect
// was observable twice.
//
// MEASURED on the base (r30-c1): the program below printed "init" twice (the
// initializer's side effect) and then "ctor".  With the fix the field
// initializer's stores live in the sfinit ALONE, so it prints "init" once.
//
// The oracle is the program's EXACT stdout (never the absence of a crash): a
// program that failed to compile would satisfy a crash-only oracle.  The row
// loops 200x so the ASan/LSan leg the suite's forced-ASan sweep turns on has
// a real run to look at.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The run's diagnostics, as one text (the sanitizer reports live there).
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The oracle: the program ran, exited 0, printed EXACTLY `out`, and the run
// carried no sanitizer report.
void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    unsigned long long bytes = 0, allocs = 0;
    const bool saw =
        bezel::test::aot_detail::parseLeakSummary(text, bytes, allocs);
    BEZEL_EXPECT_EQ(saw ? allocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(saw ? bytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// The issue's literal shape: a class with a static field initializer (whose
// side effect is observable) AND a `static constructor`, touched through a
// static method.
//
// §22.12 rule 1 (v0.361): the field initializer runs EXACTLY ONCE, so
// "init" is printed once; §22.13 (v0.361): "The static constructor, if any,
// runs after all static field initializers complete", so "ctor" is printed
// after "init".
//
// On the base this row is RED for the right reason: "init" is printed TWICE
// (the initializer ran once in the sfinit and once in the cctor's preamble).
BEZEL_TEST(static_init_7647,
           field_initializer_runs_once_alongside_a_static_constructor) {
    const JitResult r = runAot(
        "module M; "
        "class N "
        "  public static readonly A: int := Helper.Next(); "
        "  public static constructor() Console.WriteLine(\"ctor\"); end constructor; "
        "  public static method Get(): int => A; "
        "end N; "
        "class Helper "
        "  public static method Next(): int "
        "    Console.WriteLine(\"init\"); "
        "    return 1; "
        "  end Next; "
        "end Helper; "
        "class C "
        "  public static method Main(): int "
        "    for var i in 0..<200 do "
        "      _ := N.Get(); "
        "    end for; "
        "    return 0; "
        "  end Main; "
        "end C;");
    expectClean(r, "init\nctor\n");
}
