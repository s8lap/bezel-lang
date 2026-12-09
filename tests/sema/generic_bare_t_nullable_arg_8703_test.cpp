// Sema — §14.5 phase 1 / §14.2 row *(none)* / #8703: a NULLABLE argument at
// a BARE `v: T` formal is ACCEPTED, because §14.5 phase 1 binds `T` to the
// argument's static type and §14.2's unconstrained row admits any type.
//
// THE RULE.
//
// §14.5 (v0.361), *Inputs and phases*, phase 1: "a parameter type that is a
// bare type parameter X binds X to the argument's static type". The argument
// `x` here has static type `int?`, so the binding is `T := int?` — the
// binding CARRIES the nullability, because §7.1 makes nullability part of a
// type's identity.
//
// §14.2 (v0.361), the `where`-clause table, row *(none)*: "Any type, nullable
// or not. T is treated conservatively as possibly nullable." An
// UNCONSTRAINED type parameter therefore admits `int?`.
//
// §7.10 (v0.361), *Generics and nullability*: "Inside an unconstrained
// generic body, `T` is treated conservatively as possibly nullable." That is
// the conservative reading — a bare `T` may be either, so a nullable argument
// is not a mismatch.
//
// THE DEFECT (#8703, MEASURED on the base `r30-c1` @ 3733d7373).
// `ExprTC::checkAssignable` (src/sema/ExprTypecheck.cpp) ends with the PURE
// nullability drop:
//
//     if (from->nullable && !to->nullable) { reportNullable(); return; }
//
// The `to` side there is the SUBSTITUTED parameter type — but a BARE callee
// type parameter is deliberately NOT substituted (the §14.5 phase-1 rule
// makes the ARGUMENT the target in that position, so `checkAssignable` is
// asked to compare the argument against the still-free `T`). The bare `T` is
// spelled NON-nullable, so the drop fired on the very nullability the
// binding had just taken over.
//
// MEASURED on the base:
//
//     Util.Map(x, 1)     rejected with
//       "the argument `v` to call to `Map` is nullable but the target type
//        is non-nullable (§7)"
//
// — a §7 message for a §5.1 position that does not exist. The call's own
// inference had already succeeded (`T := int?`).
//
// THE FIX. The pure nullability drop does not fire when the target is a
// still-free CALLEE type parameter — an inference slot, not a conversion
// target. The `where T: notnull` spelling is NOT lost by this: §14.2's
// `notnull` row excludes a nullable type and is checked against the INFERRED
// type argument, so that call is still rejected, with the constraint's own
// diagnostic.
//
// ORACLE. The accept row asserts that the program COMPILES, RUNS, exits 0
// and prints the expected value — the issue's repro prints `k`. The 200×
// loop row is the leak/ASan boundary control: it exercises the call under the
// sanitizer and asserts 0 leaked allocations / 0 leaked bytes.
//
// Cite: spec §14.5 phase 1, §14.2 (row *(none)* and row *notnull*), §7.1,
// §7.10, v0.361.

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

// The issue's own repro, byte for byte (§14.5 phase 1's bare-`T` binding
// against a nullable argument; §14.2's unconstrained row admits any type).
//
// `loops` is 1 for the cheap row and 200 for the leak row.
std::string program(int loops) {
    return "module M; "
           "public class Util "
           "  public static method Map<T>(v: T, w: int): string "
           "    return \"k\"; "
           "  end Map; "
           "end Util; "
           "public class Program "
           "  public static method Main() "
           "    var x: int? := null; "
           "    for var i in 0..<" +
           std::to_string(loops) +
           " do "
           "      Console.WriteLine(Util.Map(x, 1)); "
           "    end for; "
           "  end Main; "
           "end Program;";
}

}  // namespace

// ── THE ISSUE'S REPRO ───────────────────────────────────────────────────────
// §14.5 phase 1: the bare `T` formal binds to the argument's static type
// (`T := int?`); §14.2 row *(none)*: an unconstrained type parameter admits
// any type, nullable or not.
//
// Pre-fix: rejected with "the argument `v` to call to `Map` is nullable but
// the target type is non-nullable (§7)".
// Post-fix: compiles, runs, prints `k`.
BEZEL_TEST(sema_generic_bare_t_nullable_arg_8703,
           issue_repro_nullable_argument_at_bare_t_formal_runs) {
    auto r = runAot(program(1));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "k\n");
}

// ── THE BOUNDARY CONTROL: 200× UNDER THE SANITIZER ──────────────────────────
// The nullable value is passed through the generic parameter 200 times under
// ASan/LSan: the row asserts 0 leaked allocations and 0 leaked bytes, and the
// exact stdout.
//
// This control is RED under a plausible wrong fix: a fix that ACCEPTS the
// call but leaves the callee's `T` bound to the NON-nullable `int` (so the
// nullable payload is written into a non-nullable slot) makes the program
// fail to compile or misbehave, so the row fails.
BEZEL_TEST(sema_generic_bare_t_nullable_arg_8703,
           nullable_argument_at_bare_t_is_leak_free_200x_control) {
    auto r = runAotChecked(program(200));
    didNotCrash(r, 0, [] {
        std::string expected;
        for (int i = 0; i < 200; ++i) expected += "k\n";
        return expected;
    }());
    assertNoLeak(r);
}
