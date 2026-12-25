// Spec-derived regression test for the TRUE REASON a built-in constructor's
// named argument draws when the name belongs to a declared form that the call
// does not satisfy.
//
// spec §22.5 "Optional parameters and named arguments" (v0.377);
// spec §22.6 "Overloading" (v0.377);
// spec §31.4 "Standard exception types" (v0.377).
//
// THE SENTENCE THAT DECIDES. §31.4 (v0.377) declares `ArgumentException`'s
// two-argument form as `constructor(message: string, paramName: string)` — so
// `paramName` IS a declared parameter of a declared form. §22.5 (v0.377) says
// every parameter that declares no default must be bound by a supplied
// argument, and §22.6 (v0.377) says a candidate that does not bind is not
// applicable. So `new ArgumentException(paramName := "p")` is correctly
// REFUSED — the form that HAS `paramName` also REQUIRES `message`, and the
// call leaves `message` unbound.
//
// THE DEFECT. The shared §22.5 binder drew the WRONG sentence: "constructor of
// built-in `ArgumentException` has no parameter named `paramName` (§22.5)".
// That sentence is FALSE — `paramName` IS a parameter of a declared form. The
// candidate set the binder draws from is FILTERED BY THE CALL'S ARITY (a row
// whose `[required, total]` window does not admit the written count is not a
// candidate), so a name that belongs to a form of a DIFFERENT arity is absent
// from the candidates and the binder falls through to its "no parameter named
// `X`" arm.
//
// MEASURED on the base of this fix (r49-m72-7233-r2 @ ac9ad0e16, `build/
// bezelc`, AOT):
//
//   new ArgumentException(paramName := "p")
//     -> "constructor of built-in `ArgumentException` has no parameter named
//         `paramName` (§22.5)";
//   base(paramName := p) into an `ArgumentException`
//     -> the same sentence.
//
// THE FIX. Before the arity-filtered binder runs, the built-in constructor's
// named arguments are matched against the DECLARED forms of the head: a form
// that carries every name the call WRITES is offered to the shared binder, and
// the binder then reports THAT form's own reason — "required parameter
// `message` is not supplied (§22.5)" — the very sentence the user-declared
// path draws for the same §22.5 violation. A name that NO declared form
// carries is not touched: there the "has no parameter named `X`" sentence is
// TRUE, and it stands.
//
// ORACLE. `runAot` — the AOT oracle. Each row asserts the SPECIFIC message
// text (never the coarse `hasErrors()` — the AOT harness synthesizes an Error
// diagnostic for a runtime crash too), and also asserts that the FALSE
// sentence is gone.
//
// ROWS.
//   Row 1 — the `new` site. RED on the base (the false sentence).
//   Row 2 — the `base(...)` chain site. RED on the base (the false sentence).
//   Row 3 — the §22.10 inheritance-clause site. RED on the base (the clause
//           site's names were ignored altogether: the program compiled and
//           ran).

#include <cstdio>
#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The TRUE reason: the form that carries `paramName` also REQUIRES `message`,
// and the call leaves it unbound.
constexpr const char* kTrueReason = "required parameter `message` is not supplied";

// The FALSE reason the base drew: `paramName` IS a declared parameter of a
// declared form, so this sentence must not appear.
constexpr const char* kFalseReason = "has no parameter named `paramName`";

bool hasError(const JitResult& r, const char* sub) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(sub) != std::string::npos) return true;
    return false;
}

void dumpDiagnostics(const JitResult& r) {
    std::fprintf(stderr, "  diagnostics (count=%zu):\n",
                 r.diagnostics.diagnostics().size());
    for (const auto& d : r.diagnostics.diagnostics())
        std::fprintf(stderr, "    [%s]\n", d.message.c_str());
}

}  // namespace

// ── §22.5: the `new` site names the UNBOUND parameter ──────────────────────
BEZEL_TEST(sema_builtin_exception_named_arg_true_reason_7233,
           new_argument_exception_partial_named_names_the_unbound_parameter) {
    const std::string source =
        "module M;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var ex := new ArgumentException(paramName := \"p\");\n"
        "    Console.WriteLine(ex.Message);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    JitResult r = runAot(source);
    if (!hasError(r, kTrueReason)) dumpDiagnostics(r);
    BEZEL_EXPECT_TRUE(hasError(r, kTrueReason));
    BEZEL_EXPECT_TRUE(hasError(r, "\xC2\xA7""22.5"));
    // The false sentence is gone.
    BEZEL_EXPECT_FALSE(hasError(r, kFalseReason));
}

// ── §22.5: the `base(...)` chain site names the UNBOUND parameter ─────────
BEZEL_TEST(sema_builtin_exception_named_arg_true_reason_7233,
           chain_argument_exception_partial_named_names_the_unbound_parameter) {
    const std::string source =
        "module M;\n"
        "public class MyEx: ArgumentException\n"
        "  public constructor(m: string, p: string) base(paramName := p); end constructor;\n"
        "end MyEx;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var ex := new MyEx(\"m\", \"p\");\n"
        "    Console.WriteLine(ex.Message);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    JitResult r = runAot(source);
    if (!hasError(r, kTrueReason)) dumpDiagnostics(r);
    BEZEL_EXPECT_TRUE(hasError(r, kTrueReason));
    BEZEL_EXPECT_TRUE(hasError(r, "\xC2\xA7""22.5"));
    BEZEL_EXPECT_FALSE(hasError(r, kFalseReason));
}

// ── §22.5: the §22.10 inheritance-clause site names the UNBOUND parameter ──
BEZEL_TEST(sema_builtin_exception_named_arg_true_reason_7233,
           clause_argument_exception_partial_named_names_the_unbound_parameter) {
    const std::string source =
        "module M;\n"
        "public class MyEx(m: string): ArgumentException(paramName := \"p\") end MyEx;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var ex := new MyEx(\"m\");\n"
        "    Console.WriteLine(ex.Message);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    JitResult r = runAot(source);
    if (!hasError(r, kTrueReason)) dumpDiagnostics(r);
    BEZEL_EXPECT_TRUE(hasError(r, kTrueReason));
    BEZEL_EXPECT_TRUE(hasError(r, "\xC2\xA7""22.5"));
    BEZEL_EXPECT_FALSE(hasError(r, kFalseReason));
}
