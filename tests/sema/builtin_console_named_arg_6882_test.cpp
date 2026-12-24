// Spec-derived regression test for issue #6882.
//
// spec §22.5 "Optional parameters and named arguments" (v0.377);
// spec §22.6 "Overloading" (v0.377); stdlib §2.1 `Console` (v0.377).
//
// THE DEFECT. `Console.Write` / `Console.WriteLine` have no user
// declaration, so they have no `MethodSymbol` and `checkCallArity` never
// bound their arguments. The ONE built-in parameter table
// (`common::kBuiltinParams`) carried NO `Console` row, so the §22.5 binder
// for built-ins (`ExprTC::checkBuiltinNamedArgs`) did not claim the call
// either: the written NAME was neither matched nor rejected, and the
// argument bound POSITIONALLY.
//
// MEASURED on the base (r30-c1 @ 642d5faac, `build/bezelc`, AOT):
//
//   Console.WriteLine(foo := "x")   -> compiled clean, printed `x`, exit 0
//   Console.Write(foo := "x")       -> compiled clean, printed `x`, exit 0
//
// §22.5 (v0.377): "a named argument binds the parameter it names" — and
// stdlib §2.1 declares `Console.Write(value: string)` /
// `Console.Write(value: Object)` / `Console.WriteLine(value: string)` /
// `Console.WriteLine(value: Object)`, so `foo` names NO parameter of
// either member and the call is a compile error (§22.6) — exactly as it is
// at a user-declared method.
//
// WHAT THE FIX DOES. The ONE table gains the §2.1 `Console` rows with the
// declared §22.5 parameter NAME (`value`) beside the declared type and the
// §7.3 nullability, so the shared binder (`ExprTC::bindArgsToParams`, the
// one the USER path runs) claims the call and draws the USER path's own
// diagnostic. No second copy of the §22.5 rule is introduced.
//
// The rows below are RED on the base and GREEN with the fix. The admitting
// twins of these rows (the declared name, the positional spelling, the
// no-argument form, a named argument out of order, the user-path twin) are
// NOT gtest rows — they are green on the base, so they pin nothing here;
// they are corpus cases, in the harvest lane's
// `corpus-candidates/` directory, each with the spec sentence that decides
// its verdict.

#include <cstring>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// A whole program whose `Main` body is `body`. The observable is written to
// stdout, never to the exit status: a process exit status is masked to 8 bits
// (`WEXITSTATUS`), and these observables are strings.
std::string prog(const std::string& body) {
    return "module M; "
           "class C "
           "  public static method Main(): int " +
           body +
           "    return 0; "
           "  end Main; "
           "end C;";
}

// True iff SOME diagnostic contains `sub`. Rejection rows assert on SPECIFIC
// message text, never on the coarse `hasErrors()` — `runAot` synthesizes an
// Error diagnostic for a runtime SIGSEGV/ICE too, so `hasErrors()` cannot
// distinguish a genuine reject from a crash.
bool hasError(const JitResult& r, const char* sub) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(sub) != std::string::npos) return true;
    return false;
}

// How many times `sub` occurs in the diagnostic text. The AOT harness folds
// the compiler's whole stderr into ONE diagnostic message, so a program's
// error COUNT is the number of occurrences, not the number of diagnostics.
std::size_t countOccurrences(const JitResult& r, const char* sub) {
    std::size_t n = 0;
    for (const auto& d : r.diagnostics.diagnostics()) {
        std::string::size_type at = 0;
        while ((at = d.message.find(sub, at)) != std::string::npos) {
            ++n;
            at += std::strlen(sub);
        }
    }
    return n;
}

void dumpDiagnostics(const JitResult& r) {
    std::fprintf(stderr, "  diagnostics (count=%zu):\n",
                 r.diagnostics.diagnostics().size());
    for (const auto& d : r.diagnostics.diagnostics())
        std::fprintf(stderr, "    [%s]\n", d.message.c_str());
}

// The SHARED §22.5 binder's own string — the one a user-declared callee
// draws. Asserting it is what pins "the same binder, not a second copy".
constexpr const char* kUnknownNameDiag = "has no parameter named";

// The console arm's own arity refusal (stdlib §2.1's overload set).
constexpr const char* kArityDiag = "has no overload that accepts";

// The binder's LIMITATION-1 sentence — the one that says a built-in member
// carries no parameter names. For `Console.Write` it is FALSE: the member
// DOES carry the declared name `value`, so this sentence must not appear
// beside the console arm's arity refusal.
constexpr const char* kNoNamesDiag = "named arguments are not supported";

}  // namespace

// ── the refusal ────────────────────────────────────────────────────────────

BEZEL_TEST(builtin_console_named_arg_6882,
           console_writeline_with_a_name_that_names_no_parameter_is_refused) {
    // FAIL-WITHOUT: on the base this compiled clean, printed `x` and exited
    // 0 — the name was discarded and the argument bound positionally.
    JitResult r = runAot(prog("    Console.WriteLine(foo := \"x\"); "));
    if (!hasError(r, kUnknownNameDiag)) dumpDiagnostics(r);
    BEZEL_EXPECT_TRUE(hasError(r, kUnknownNameDiag));
    // The shared binder's own wording, and the name it names.
    BEZEL_EXPECT_TRUE(hasError(r, "`foo`"));
    BEZEL_EXPECT_TRUE(hasError(r, "\xC2\xA7""22.5"));
    // …and it is the USER path's diagnostic, not a built-in-specific
    // wording: the same sentence a user-declared method draws.
    BEZEL_EXPECT_TRUE(hasError(r, "call to built-in `Console.WriteLine`"));
}

BEZEL_TEST(builtin_console_named_arg_6882,
           console_write_with_a_name_that_names_no_parameter_is_refused) {
    JitResult r = runAot(prog("    Console.Write(foo := \"x\"); "));
    if (!hasError(r, kUnknownNameDiag)) dumpDiagnostics(r);
    BEZEL_EXPECT_TRUE(hasError(r, kUnknownNameDiag));
    BEZEL_EXPECT_TRUE(hasError(r, "`foo`"));
    BEZEL_EXPECT_TRUE(hasError(r, "call to built-in `Console.Write`"));
}

// ── one call, one error ────────────────────────────────────────────────────
//
// A `Console` call at an argument count the member declares no form for is
// refused by the CONSOLE ARM (stdlib §2.1's overload set) — and the §22.5
// binder, which reads the table's rows for the EXACT argument count, finds
// no row there and adds its own LIMITATION-1 sentence on top. Two
// diagnostics for one call, where the USER path draws one.
//
// The LIMITATION-1 sentence is also FALSE for the member: `Console.Write`
// DOES carry the declared §22.5 name `value` (the first row above proves
// it), so the sentence reads as a claim about `Console.Write` when it is a
// claim about the 2-argument form only.
//
// So where the console arm has refused the number of arguments, the §22.5
// binder stands down — one call, one error, as at a user method.
//
// FAIL-WITHOUT: on the base this program compiles clean (the bad name is
// discarded) and draws only the console arm's arity refusal; with the
// #6882 table rows alone it draws that refusal PLUS the false
// LIMITATION-1 sentence.
BEZEL_TEST(builtin_console_named_arg_6882,
           a_console_call_at_an_undeclared_arity_draws_one_error) {
    JitResult r = runAot(prog("    Console.WriteLine(foo := \"x\"); "
                               "    Console.Write(\"a\", value := \"b\"); "));
    if (!hasError(r, kUnknownNameDiag)) dumpDiagnostics(r);
    // The §22.5 name refusal — the one the first row above pins — is there.
    BEZEL_EXPECT_TRUE(hasError(r, kUnknownNameDiag));
    // The console arm's own arity refusal is there.
    BEZEL_EXPECT_TRUE(hasError(r, kArityDiag));
    // …and the binder's LIMITATION-1 sentence is NOT: it would be a second
    // error for the same call, and a false claim about `Console.Write`.
    BEZEL_EXPECT_TRUE(!hasError(r, kNoNamesDiag));
    // The console arm's arity refusal appears ONCE — one call, one error.
    BEZEL_EXPECT_EQ(countOccurrences(r, kArityDiag), std::size_t(1));
    // …and the binder's LIMITATION-1 sentence appears NOT AT ALL.
    BEZEL_EXPECT_EQ(countOccurrences(r, kNoNamesDiag), std::size_t(0));
}
