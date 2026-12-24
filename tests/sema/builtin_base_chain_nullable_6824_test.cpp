// Spec-derived regression test for issue #6824.
//
// spec §7.3 "Assigning `null` to a non-nullable target" (v0.377);
// spec §7 "parameter pass" (v0.377); spec §31.4 "Standard exception types"
// (v0.377); spec §12.8 "Constructor chaining" (v0.377).
//
// THE DEFECT. A `base(...)` chain call into a BUILT-IN exception has no
// user declaration, so it carries no TypeSymbol on `baseTypes` and no
// ConstructorSymbol — and the chain call reached NO check. A nullable
// `string?` passed through a user exception's `base(m)` initializer into a
// built-in exception's `message: string` parameter was accepted, and the
// null reached `Exception.Message`.
//
// MEASURED on the base (r30-c1 @ 642d5faac, `build/bezelc`, AOT):
//
//   class MyEx: Exception constructor(m: string?) base(m); end constructor;
//   var ex := new MyEx(null);
//     -> compiled clean, printed an EMPTY line, exit 0
//
// §7.3: "a nullable value is not assignable to a non-nullable target", and
// §31.4 declares the base `Exception` surface with `constructor(message:
// string)` — a NON-NULLABLE `message`. The `new` site of the SAME
// constructor (`new Exception(m)` with the same nullable `m`) is already
// refused by `ExprTC::checkBuiltinNullableCtorArgs`, so two spellings of one
// construction disagreed in ADMISSION.
//
// WHAT THE FIX DOES. The §7.3 gate for a built-in constructor reads the
// ARGUMENT LIST rather than the `new` expression, so the `base(...)` chain
// site is checked by the SAME body, against the SAME declared surface (the
// ONE built-in parameter table's §7.3 nullability mask). The two
// construction sites of one built-in constructor cannot disagree.
//
// The rows below are RED on the base and GREEN with the fix. The admitting
// twins of these rows (the non-nullable parameter, the narrowed and the
// coalesced parameter, the no-argument form, the two-argument form, the
// `new`-site twin, the user-base twin) are NOT gtest rows — they are green
// on the base, so they pin nothing here; they are corpus cases, in the
// harvest lane's `corpus-candidates/` directory, each with the spec
// sentence that decides its verdict.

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

// A program whose `MyEx` class derives from the built-in `Exception` and
// whose constructor chains `base(...)` with the given argument list.
std::string derivedProg(const std::string& ctorArgs,
                        const std::string& chainArgs,
                        const std::string& body) {
    return "module M; "
           "public class MyEx: Exception "
           "  public constructor(" + ctorArgs + ") base(" + chainArgs +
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

// The §7.3 gate's own sentence, the one the `new` site of the same
// constructor already draws.
constexpr const char* kNullableDiag =
    "is nullable but the target type is non-nullable (\xC2\xA7""7)";

}  // namespace

// ── the refusal ────────────────────────────────────────────────────────────

BEZEL_TEST(builtin_base_chain_nullable_6824,
           base_with_a_nullable_message_parameter_is_refused) {
    // FAIL-WITHOUT: on the base this compiled clean, printed an EMPTY line
    // (the null reached `Exception.Message`) and exited 0.
    JitResult r = runAot(derivedProg("m: string?", "m",
                                     "    var ex := new MyEx(null); "
                                     "    Console.WriteLine(ex.Message); "));
    if (!hasError(r, kNullableDiag)) dumpDiagnostics(r);
    BEZEL_EXPECT_TRUE(hasError(r, kNullableDiag));
    // The gate's own wording, naming the built-in constructor it read the
    // declared surface from — the same sentence `new Exception(m)` draws.
    BEZEL_EXPECT_TRUE(hasError(r, "argument to `Exception` constructor"));
}

BEZEL_TEST(builtin_base_chain_nullable_6824,
           base_with_a_nullable_cause_parameter_is_refused) {
    // FAIL-WITHOUT: on the base this compiled clean and the program
    // SEGFAULTED (exit 139) — the null `cause` reached the runtime's cause
    // snapshot.
    JitResult r = runAot(derivedProg("m: string, c: Exception?", "m, c",
                                     "    var c: Exception? := null; "
                                     "    var ex := new MyEx(\"m\", c); "));
    if (!hasError(r, kNullableDiag)) dumpDiagnostics(r);
    BEZEL_EXPECT_TRUE(hasError(r, kNullableDiag));
}

BEZEL_TEST(builtin_base_chain_nullable_6824,
           base_with_a_literal_null_message_is_refused) {
    JitResult r = runAot(derivedProg("m: string?", "m",
                                     "    var ex := new MyEx(null); "));
    if (!hasError(r, kNullableDiag)) dumpDiagnostics(r);
    BEZEL_EXPECT_TRUE(hasError(r, kNullableDiag));
}
