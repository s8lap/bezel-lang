// Sema — §22.4 / §7.9 / #11053: an inline `out var` at a GENERIC method's
// `out x: T` parameter takes its DEFAULT-INITIALIZATION obligation from the
// SUBSTITUTED type, not from the bare `T`.
//
// THE RULE.
//
// §22.4 (v0.376), *Inline `out` declarations*: "`out var name` declares a new
// variable inline. Its type is inferred from the method's `out` parameter
// declaration; an explicit type annotation is not permitted in the inline
// form." At a GENERIC callee that parameter declaration is read at THIS
// instantiation (§14.1 / §14.5), so the inline variable's type is the
// SUBSTITUTED one.
//
// §22.4's *Scope is not definite assignment* paragraph then splits the
// recipients by that type:
//
//   "On a path where the call may not have run, a read of a
//    non-nullable-reference-typed out variable is a compile error, exactly as
//    for any other unassigned non-nullable local; value-typed and nullable
//    out variables follow §7.9's default-initialization rules (the default
//    value or `null` is what such a path observes)."
//
// So the SUBSTITUTED type decides:
//
//   * `long`  — a value type: §7.9's default-initialization rules apply, the
//               default value (0) is what the skipped path observes, and the
//               read is LEGAL.
//   * `string` — a non-nullable reference type: it has no default, so the read
//               on the skipped path is a COMPILE ERROR, exactly as for any
//               other unassigned non-nullable local.
//
// THE DEFECT (#11053, MEASURED on the base `r44-w03` @ 8872d9a695).
//
// `ExprTC::typeCall`'s generic-method out-var re-type
// (src/sema/ExprTypecheck_Calls.cpp) SUBSTITUTES the inline recipient's
// `declType` — `loc->declType = concrete` — so the recipient's TYPE was
// already right at the base. But the DEFINITE-ASSIGNMENT OBLIGATION is a
// SEPARATE bit on the LocalSymbol (`outVarNeedsDefiniteAssignment`), and it
// was recorded EARLIER — at the inline declaration itself
// (src/sema/ExprTypecheck_Exprs.cpp) — from the UNSUBSTITUTED formal, the
// bare `T`.
//
// `isNonNullableReferenceType` reads a declaration-less Named — a bare type
// parameter — as a non-nullable reference type (§7.10's own rule for an
// unconstrained `T`). So EVERY generic `out var` was flagged as
// definite-assignment-tracked, and a VALUE-TYPED one was refused where §22.4
// promises its default.
//
// MEASURED at BASE:
//
//   if f and Store<long>(9L, out var l) then ... end;
//   return l;
//     → rejected with
//       "read of unassigned local `l` (definite-assignment rule — every read
//        must follow an assignment on every reaching path)"
//
// The rejection tracked the FORMAL's shape, not the substitution's: the very
// same program with `Store<string>(...)` is refused for a DIFFERENT reason
// (a non-nullable reference type has no default), and with the type argument
// spelled as a value type it compiles and runs.
//
// THE FIX.
//
// The flag is updated where the type is substituted — the same pairing the
// CONSTRUCTOR path already makes (`typeInlineOutArguments`, which sets the
// recipient's type and the flag together). A substitution that leaves the
// type alone leaves the flag alone too.
//
// THE REJECTION THAT MUST SURVIVE. The fix does not admit the
// non-nullable-reference-typed recipient: `Store<string>(...)` is still
// refused, with the same definite-assignment diagnostic, because a
// non-nullable reference type has no default.
//
// ORACLE. The accept rows assert that the program COMPILES, RUNS, exits 0 and
// prints the expected value — on the skipped path the value is the §7.9
// default (0), and on the path where the call ran it is the callee's value.
// The 200× loop row is the leak/ASan boundary control: it exercises the
// inline `out var`'s storage under the sanitizer and asserts 0 leaked
// allocations / 0 leaked bytes.
//
// Cite: spec §22.4, §7.9, §14.1, §14.5, v0.376.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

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

// The program ran to completion: it compiled, the sanitizer leg really ran (a
// toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
// LSan prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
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

// The generic method under test. §22.4: the inline `out var` recipient's type
// is inferred from the method's `out` parameter declaration — here the bare
// `T` — read at THIS instantiation (§14.1 / §14.5).
std::string genericMethod() {
    return "  static method Store<T>(v: T, out x: T): bool "
           "    x := v; "
           "    return true; "
           "  end Store; ";
}

// The VALUE-TYPED substitution: `T := long`. §22.4: "value-typed and nullable
// out variables follow §7.9's default-initialization rules (the default value
// or `null` is what such a path observes)" — so the read after the short-
// circuited call is legal and observes 0.
//
// `skip` writes the short-circuit guard's value: `false` makes the call NOT
// run (the skipped path, where the DEFAULT is what is observed); `true`
// makes it run (the callee's value).
std::string valueTypedProgram(bool skip, int loops) {
    return "module M; "
           "public class Program "
           + genericMethod() +
           "  static method F(f: bool): long "
           "    if f and Store<long>(9L, out var l) then "
           "      Console.WriteLine(\"ran\"); "
           "    end; "
           "    return l; "
           "  end F; "
           "  public static method Main(): int "
           "    for var i in 0..<" +
           std::to_string(loops) +
           " do "
           "      Console.WriteLine(F(" +
           (skip ? "false" : "true") +
           ")); "
           "    end for; "
           "    return 0; "
           "  end Main; "
           "end Program;";
}

// The INFERRED substitution: `T := long` bound by §14.5 phase 1 from the
// OTHER argument (no explicit type-argument list). The same obligation, the
// same substituted type.
std::string inferredValueTypedProgram() {
    return "module M; "
           "public class Program "
           + genericMethod() +
           "  static method F(f: bool): long "
           "    if f and Store(9L, out var l) then "
           "      Console.WriteLine(\"ran\"); "
           "    end; "
           "    return l; "
           "  end F; "
           "  public static method Main(): int "
           "    Console.WriteLine(F(false)); "
           "    return 0; "
           "  end Main; "
           "end Program;";
}

}  // namespace

// ── THE ISSUE'S REPRO ───────────────────────────────────────────────────────
// §22.4: the inline `out var`'s type is inferred from the method's `out`
// parameter declaration, read at this instantiation (§14.1 / §14.5), so the
// substituted type is `long`; §22.4: a value-typed out variable follows §7.9's
// default-initialization rules, so the read on the skipped path is legal and
// observes the default (0).
//
// Pre-fix: rejected with "read of unassigned local `l` (definite-assignment
// rule — every read must follow an assignment on every reaching path)".
// Post-fix: compiles, runs, prints `0` (the §7.9 default) — the skipped path
// never ran the call.
BEZEL_TEST(sema_generic_out_var_default_11053,
           issue_repro_generic_out_var_value_type_reads_default) {
    auto r = runAot(valueTypedProgram(true, 1));
    didNotCrash(r, 0, "0\n");
}

// ── THE INFERRED-SUBSTITUTION TWIN ──────────────────────────────────────────
// §14.5 phase 1: the type parameter is bound by the OTHER argument (no
// explicit type-argument list). The substituted type is `long` all the same,
// so the read on the skipped path is legal and observes the default (0).
BEZEL_TEST(sema_generic_out_var_default_11053,
           inferred_substitution_value_type_reads_default) {
    auto r = runAot(inferredValueTypedProgram());
    didNotCrash(r, 0, "0\n");
}

// ── THE CALLED-PATH CONTROL ─────────────────────────────────────────────────
// The same program with the guard TRUE: the call RAN, so the recipient holds
// the callee's value (9), not the default. The fix must not turn the value
// into a default on the path where the call ran.
BEZEL_TEST(sema_generic_out_var_default_11053,
           called_path_observes_the_callee_value) {
    auto r = runAot(valueTypedProgram(false, 1));
    didNotCrash(r, 0, "ran\n9\n");
}

// ── THE REJECTION THAT MUST SURVIVE ─────────────────────────────────────────
// §22.4: "a read of a non-nullable-reference-typed out variable is a compile
// error, exactly as for any other unassigned non-nullable local". The
// substituted type is `string` — a non-nullable reference type with no
// default — so the read on the skipped path stays refused, with the same
// diagnostic.
//
// This shape is NOT a row here: it is GREEN on the base (the base refuses it
// with the same diagnostic, because the base's flag followed the FORMAL's
// shape too) — and a row that is green on the base pins nothing (lane
// contract §7). It is a corpus candidate instead:
// /var/tmp/bezel-scratch/r49-m43-10640/probes/corpus-candidates/r49_11053_0001.bzl
// (expect: reject, diagnostic: unassigned). The harvest lane makes it a
// corpus case, and the gate sweeps it.

// ── THE BOUNDARY CONTROL: 200× UNDER THE SANITIZER ──────────────────────────
// The inline `out var`'s storage is written by the callee and read by the
// caller, so the shape is exercised 200 times under ASan/LSan: the row
// asserts 0 leaked allocations and 0 leaked bytes, and the exact stdout.
//
// This control is RED under a plausible wrong fix: a fix that ACCEPTS the
// call but leaves the inline `out var` bound to the callee's still-unbound
// `T` (so the read has no type to lower through) makes the program fail to
// compile, so the row fails.
BEZEL_TEST(sema_generic_out_var_default_11053,
           inline_out_var_recipient_is_typed_and_leak_free_200x_control) {
    auto r = runAotChecked(valueTypedProgram(true, 200));
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "0\n";
    didNotCrash(r, 0, expected);
    assertNoLeak(r);
}
