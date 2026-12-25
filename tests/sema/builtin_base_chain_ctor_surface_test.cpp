// Spec-derived regression test for the `base(...)` chain site of a BUILT-IN
// exception.
//
// spec §5.1 "Implicit conversions" (v0.377);
// spec §22.5 "Optional parameters and named arguments" (v0.377);
// spec §22.6 "Overloading" (v0.377);
// spec §12.8 "Constructor chaining" (v0.377);
// spec §17.7 "Standard-library builtins have a closed constructor surface"
// (v0.377);
// spec §31.4 "Standard exception types" (v0.377).
//
// THE DEFECT. The built-in exception family has NO user declaration, so a
// `base(...)` chain call into one carries no TypeSymbol on `baseTypes` and
// no ConstructorSymbol — and the chain call reached NO check. The `new` site
// of the SAME constructor is checked by four bodies (§22.5 the names, §7.3
// the nullability, §5.1 the types, §17.7/§31.4 the closed surface), so two
// spellings of one construction disagreed in ADMISSION.
//
// MEASURED on the base (r30-c1 @ 642d5faac, `build/bezelc`, AOT):
//
//   base(m) with `m: int`   -> reached CODEGEN and ABORTED the LLVM
//                               verifier ("Load operand must be a pointer")
//                               — a miscompile, not a diagnostic;
//   base(a, b, c)           -> compiled clean; the surplus arguments were
//                               DROPPED IN SILENCE;
//   base(m := m)            -> compiled clean; the name named no parameter
//                               of the declared constructor and was neither
//                               matched nor rejected.
//
// WHAT THE FIX DOES. The chain call is led into the `new` site's OWN
// bodies — `checkBuiltinExceptionCtorSurface` (§17.7, §31.4),
// `checkBuiltinCtorNamedArgs` (§22.5), `checkBuiltinNullableCtorArgs`
// (§7.3) and `checkBuiltinCtorArgTypes` (§5.1) — so ONE function answers
// for both construction sites of one built-in constructor and no second copy
// of any rule is introduced. The §22.5 binding the chain call produces is
// published on the chain-call node, and codegen's chain-call arm reads it,
// so a reordered named chain stores the right argument in each slot.
//
// The rows below are RED on the base and GREEN with the fix. The admitting
// twins of these rows (the plain positional chain, the named chain in
// declaration order, the `new` site of the same constructor, the parameterless
// form, the cause form) are NOT gtest rows — they are green on the base, so
// they pin nothing here; they are corpus cases, in the harvest lane's
// `corpus-candidates/` directory, each with the spec sentence that decides
// its verdict.
//
// This subject has NO issue number: `gh issue list --state all` was searched
// for the mechanism ("base chain built-in exception", "chain call exception
// named argument", "base constructor chain arity check", "Exception base
// call argument type check") and for the programs themselves, and no OPEN
// or CLOSED issue covers the argument TYPES, the argument COUNT or the
// argument NAMES at the built-in exception chain site. (#6824 covers the
// NULLABILITY at that site; #6882 covers the named argument on
// `Console.Write` / `Console.WriteLine`.)

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotOut;

namespace {

// A program whose `MyEx` class derives from the built-in exception `head`
// and whose constructor chains `base(...)` with the given argument list.
std::string chainProg(const std::string& head,
                      const std::string& ctorParams,
                      const std::string& chainArgs,
                      const std::string& body) {
    return "module M; "
           "public class MyEx: " + head + " "
           "  public constructor(" + ctorParams + ") base(" + chainArgs +
           "); end constructor; "
           "end MyEx; "
           "public class C "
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

void dumpDiagnostics(const JitResult& r) {
    std::fprintf(stderr, "  diagnostics (count=%zu):\n",
                 r.diagnostics.diagnostics().size());
    for (const auto& d : r.diagnostics.diagnostics())
        std::fprintf(stderr, "    [%s]\n", d.message.c_str());
}

// The §5.1 gate's own sentence — the one `new Exception("a", 42)` draws.
constexpr const char* kTypeDiag =
    "is not implicitly convertible to the target type";

// The §17.7 / §31.4 closed-surface sentence — the one
// `new Exception("a", "b", "c")` draws.
constexpr const char* kSurfaceDiag = "matches no constructor";

// The §22.5 binder's own sentence — the one a user-declared method draws.
constexpr const char* kUnknownNameDiag = "has no parameter named";

}  // namespace

// ── §5.1: the argument TYPES ──────────────────────────────────────────────

BEZEL_TEST(builtin_base_chain_ctor_surface,
           base_with_a_wrongly_typed_message_parameter_is_refused) {
    // FAIL-WITHOUT: on the base this reached CODEGEN and aborted the LLVM
    // verifier — the message slot was read as a string from an `int` slot.
    JitResult r = runAot(chainProg(
        "Exception", "m: int", "m", "    var ex := new MyEx(42); "));
    if (!hasError(r, kTypeDiag)) dumpDiagnostics(r);
    BEZEL_EXPECT_TRUE(hasError(r, kTypeDiag));
    BEZEL_EXPECT_TRUE(hasError(r, "\xC2\xA7""5.1"));
    // …and it is the `new` site's own sentence, naming the built-in
    // constructor it read the declared surface from.
    BEZEL_EXPECT_TRUE(hasError(r, "`message` argument"));
}

BEZEL_TEST(builtin_base_chain_ctor_surface,
           base_with_a_wrongly_typed_cause_parameter_is_refused) {
    // FAIL-WITHOUT: on the base this reached CODEGEN and aborted the LLVM
    // verifier — the cause slot was read as an exception object from an
    // `int` slot.
    JitResult r = runAot(chainProg(
        "Exception", "m: string, c: int", "m, c",
        "    var ex := new MyEx(\"m\", 7); "));
    if (!hasError(r, kTypeDiag)) dumpDiagnostics(r);
    BEZEL_EXPECT_TRUE(hasError(r, kTypeDiag));
}

// ── §17.7 / §31.4: the argument COUNT ─────────────────────────────────────

BEZEL_TEST(builtin_base_chain_ctor_surface,
           base_with_surplus_arguments_is_refused) {
    // FAIL-WITHOUT: on the base this compiled clean and the surplus
    // arguments were dropped in silence.
    JitResult r = runAot(chainProg(
        "Exception", "m: string, c: Exception, e: Exception", "m, c, e",
        "    var inner := new Exception(\"inner\"); "
        "    var ex := new MyEx(\"m\", inner, inner); "));
    if (!hasError(r, kSurfaceDiag)) dumpDiagnostics(r);
    BEZEL_EXPECT_TRUE(hasError(r, kSurfaceDiag));
    BEZEL_EXPECT_TRUE(hasError(r, "\xC2\xA7""31.4"));
    // …and the refusal is the `new` site's OWN sentence, at the chain site.
    BEZEL_EXPECT_TRUE(hasError(r, "base(...)"));
}

// ── §22.5: the argument NAMES ─────────────────────────────────────────────

BEZEL_TEST(builtin_base_chain_ctor_surface,
           base_with_a_name_that_names_no_parameter_is_refused) {
    // FAIL-WITHOUT: on the base this compiled clean — the name named no
    // parameter of the declared constructor and was neither matched nor
    // rejected.
    JitResult r = runAot(chainProg(
        "Exception", "m: string", "m := m",
        "    var ex := new MyEx(\"hello\"); "));
    if (!hasError(r, kUnknownNameDiag)) dumpDiagnostics(r);
    BEZEL_EXPECT_TRUE(hasError(r, kUnknownNameDiag));
    BEZEL_EXPECT_TRUE(hasError(r, "`m`"));
    BEZEL_EXPECT_TRUE(hasError(r, "\xC2\xA7""22.5"));
}

// ── §22.5: a reordered named chain is HONOURED, not refused ──────────────
//
// §22.5 (v0.377): "Named arguments may appear in any order after positional
// arguments." The chain site binds a named argument to the parameter it
// NAMES, and the binding is published for codegen — so `base(cause := c,
// message := m)` stores `m` in the message slot. This row is RED on the
// base: the base bound the arguments POSITIONALLY (the name was ignored),
// so the message slot received the CAUSE.
BEZEL_TEST(builtin_base_chain_ctor_surface,
           a_reordered_named_chain_still_stores_the_message) {
    BEZEL_EXPECT_EQ(
        runAotOut(chainProg(
            "Exception", "m: string, c: Exception", "cause := c, message := m",
            "    var inner := new Exception(\"inner\"); "
            "    var ex := new MyEx(\"outer\", inner); "
            "    Console.WriteLine(ex.Message); ")),
        std::string("outer"));
}
