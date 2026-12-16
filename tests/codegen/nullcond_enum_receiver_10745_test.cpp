// Codegen — #10745 / §7.5, §26.5 rule 2, §10.3, §26.1, CG30, CG29 (v0.361).
//
// THE DEFECT. A null-conditional CALL at a NON-NULLABLE ENUM receiver
// (`e?.M()`) lowers to NOTHING: the call is dropped, the enclosing store is
// degraded to a zero behind codegen's #2434 note, and the program prints
// nothing where the member's value belongs — while the `.` spelling of the
// SAME member on the SAME receiver performs the access.
//
// §7.5 (v0.361): "`x?.M` returns null if `x` is null; otherwise it performs the
// access. The result type is always nullable". §26.5 rule 2: the member is
// resolved as `x.M` does, at the receiver's underlying non-nullable type. The
// receiver here is NOT nullable, so it is never null: the access always
// performs and the result is the member's value lifted to nullable.
//
// MECHANISM (MEASURED from the source). `lowerNullCondCall`
// (src/codegen/LlvmBackend_Calls2.cpp) admits a VALUE-shaped receiver only
// when the CALLEE's own `this` IS that value — the `valueRecv` arm added for
// #9243, which serves `extension` methods. An ENUM member's `this` IS the
// receiver value (§10.3 / CG30: "an enum instance method takes the enum value
// (its underlying integer, default i32) as `this`, not a pointer — enums are
// value types"), but `calleeThisTy` was computed ONLY for an extension
// method, so an enum member was never admitted: the receiver — a plain
// integer value, not a pointer — tripped the "fail-fast on non-pointer"
// guard, the function returned `nullptr`, and the `?.` call lowered to
// NOTHING.
//
// This is the this-by-VALUE twin of #10628 (the this-by-POINTER twin: a
// RECORD or a CHOICE receiver), fixed by the SAME `valueRecv` rule — the
// callee's own `this` type is now read for an enum member too, so the two
// spellings of ONE access pass the receiver identically.
//
// MEASURED pre-fix (r30-c1 @ c0a573996), `bezelc` on the issue's literal
// repro: the program printed "0" (the `?? 0` fallback — the access never
// happened) and exited 0, with the note "internal: lowerLocalDecl's
// initializer expression failed to lower to a value for this local's slot
// (degraded to a zero-initialized value) — #2434"; the `.` spelling of the
// SAME member on the SAME receiver printed "1".
//
// ORACLE. `runAot` (the strict AOT path — fork-isolated Driver::compileFile +
// clang link + native exec; never the deprecated in-process JIT harness). 200
// iterations, exact stdout, exact exit code, and the ASan / LeakSanitizer
// legs (`assertNoLeak`).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAot;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, it exited with the program's own
// exit code, it printed EXACTLY the expected output, and neither
// AddressSanitizer nor the runtime's §28.9 over-release check fired.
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
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

}  // namespace

// The issue's repro, verbatim: a null-conditional CALL at a NON-NULLABLE
// ENUM receiver. §26.5 rule 2 resolves the member as `e.Idx()` does, §10.3
// makes the enum member's `this` the receiver VALUE (the underlying
// integer), and §7.5 performs the access (the receiver is never null).
//
// MEASURED pre-fix (r30-c1 @ c0a573996): printed "0", exit 0, with the
// #2434 "initializer expression failed to lower to a value" note.
BEZEL_TEST(nullcond_enum_receiver_10745,
           nullcond_call_at_non_nullable_enum_receiver_spec_7_5) {
    JitResult r = runAot(
        "module M; "
        "public enum E "
        "  A, B; "
        "  public method Idx(): int => int(this); "
        "end E; "
        "public class Prog "
        "  public static method Main() "
        "    for var i in 0..<200 do "
        "      var e := E.B; "
        "      if i = 199 then "
        "        var a := e?.Idx(); "
        "        Console.WriteLine(a ?? 0); "
        "      end if; "
        "    end for; "
        "  end Main; "
        "end Prog;");
    expectClean(r, 0, "1\n");
}

// The same shape with an ARGUMENT and a `string` result: the `?.` spelling
// lowers the ARGUMENTS too (§7.5's "the argument and index expressions of
// the skipped suffixes are not evaluated either" — the argument IS evaluated
// here, because the receiver is never null), and the result is lifted to
// nullable (§7.5: "The result type is always nullable").
//
// MEASURED pre-fix (r30-c1 @ c0a573996): printed "-", exit 0, with the
// #2434 note.
BEZEL_TEST(nullcond_enum_receiver_10745,
           nullcond_call_at_enum_receiver_with_argument_spec_7_5) {
    JitResult r = runAot(
        "module M; "
        "public enum E "
        "  A, B; "
        "  public method Add(k: int): int => int(this) + k; "
        "  public method Label(): string => \"E\"; "
        "end E; "
        "public class Prog "
        "  public static method Main() "
        "    for var i in 0..<200 do "
        "      var e := E.B; "
        "      if i = 199 then "
        "        var a := e?.Add(10); "
        "        var s := e?.Label(); "
        "        Console.WriteLine(a ?? 0); "
        "        Console.WriteLine(s ?? \"-\"); "
        "      end if; "
        "    end for; "
        "  end Main; "
        "end Prog;");
    expectClean(r, 0, "11\nE\n");
}
