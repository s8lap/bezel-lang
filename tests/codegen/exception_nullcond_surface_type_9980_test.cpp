// Regression tests for issue #9980 — the `?.` spelling left a built-in
// exception receiver's REFERENCE-TYPED §31.4 surface member UNTYPED, so a
// wrong-typed assignment compiled and a chained access degraded to nothing.
//
// ── THE DEFECT ─────────────────────────────────────────────────────────────
//
// language spec §31.4 "Standard exception types" (v0.235) declares each
// built-in exception type as an ordinary `public class`/`public record` with
// a CLOSED member surface: `Exception.Message: string`, `Exception.
// StackTrace: string`, `Exception.CauseChain: Array<ExceptionInfo>`,
// `Exception.SupersededChain: Array<ExceptionInfo>` and
// `ArgumentException.ParamName: string?`.
//
// language spec §7.5 (v0.359) defines the null-conditional access: "`x?.M`
// returns null if `x` is null; otherwise it performs the access. **The
// result type is always nullable.**" So `e?.Message` on a built-in exception
// receiver has type `string?` — and `var m: int := e?.Message;` must be
// REFUSED, exactly as the `.` spelling refuses it (§5.1 for the `.` spelling's
// non-nullable `string`, §7 for the `?.` spelling's `string?`).
//
// The `.` spelling types that surface BY NAME for a DECLARATION-LESS built-in
// receiver (resolveMemberAccess's "#600 phase c" block: `Message` /
// `StackTrace` / `CauseChain` / `SupersededChain` / `ParamName`). The `?.`
// spelling is a DISTINCT AST node (`ast::NullCondMemberExpr`) with its own
// resolver (`ExprTC::resolveNullCondMember`,
// src/sema/ExprTypecheck_Calls.cpp), and that resolver had NO twin of that
// block — only stdlib §2.15's three fault-location members were typed there
// (the #2337 arm). A §31.4 member read through `?.` on a built-in receiver
// was therefore left UNTYPED, and an UNTYPED `?.` node is a SILENT ACCEPT:
//
//   * `var m: int := e?.Message;` COMPILED (exit 0). The program then read
//     the message POINTER's bits as the int — MEASURED on the base: it
//     printed `2455232`, the pointer value, where the `.` spelling refuses
//     the same assignment;
//   * a chained access (`e?.Message.Length`) degraded to NOTHING behind the
//     #2434 warning ("lowerLocalDecl's initializer expression failed to
//     lower to a value for this local's slot (degraded to a zero-initialized
//     value)"), because codegen's §7.5 chain lowering needs the SEGMENT's
//     type.
//
// ── THE FIX ────────────────────────────────────────────────────────────────
//
// The `.` spelling's whole "#600 phase c" block is now ONE helper
// (`ExprTC::builtinExcSurfaceMemberType`), asked by BOTH spellings, so §7.5
// rule 2 ("`x?.M` resolves `M` as `x.M` does") holds for the member's TYPE as
// well as for its existence (fix #9942 gave the two spellings ONE refusal
// sentence). The `?.` spelling lifts the member's DECLARED type to its
// nullable form — the ONE difference §7.5 states ("The result type is always
// nullable") — so `e?.Message` is `string?`, `e?.CauseChain` is
// `Array<ExceptionInfo>?` and `e?.ParamName` is `string?` (already nullable,
// so the lift is a no-op).
//
// Row 1 is the issue's own repro: RED on the base (the program compiles and
// the assertion finds no diagnostic), GREEN with the fix.
// Row 2 is the chained read the issue names as its second consequence: RED on
// the base (the read degrades to a zero-initialized slot and prints `-1`),
// GREEN with the fix (it prints the message's length).

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"   // runAot / runAotChecked — AOT test harness
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// Returns true iff the run produced an Error diagnostic containing `needle`.
// Per tests/README.md: runAot's WIFSIGNALED path also synthesizes an Error
// diagnostic for a runtime crash, so a genuine compile-time rejection must be
// distinguished by asserting on the diagnostic TEXT (this helper), never by
// exit code or `!r.ran` alone — the precedent in
// tests/codegen/exception_nullcond_member_9942_test.cpp.
bool hasError(const std::string& program, const char* needle) {
    auto r = runAot(program);
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity == bezel::Severity::Error &&
                d.message.find(needle) != std::string::npos)
            return true;
    }
    return false;
}

// The §7 nullability sentence the `?.` spelling's `string?` result draws at a
// non-nullable target. The `.` spelling's `string` result draws §5.1's
// conversion sentence instead ("the initializer for `m` has a type that is
// not implicitly convertible to the target type (§5.1)") — the two
// spellings' sources have different types, so their diagnostics differ; what
// they must agree on is that the assignment is REFUSED.
const char* kNullableInitializer =
    "the initializer for `m` is nullable but the target type is "
    "non-nullable (\xC2\xA7""7)";

// The issue's repro, verbatim: the `?.` spelling of `Message` on a built-in
// `Exception` receiver, assigned to an `int`.
const char* kRepro =
    "module M; "
    "public class Program "
    "  public static method Main() "
    "    try "
    "      throw new Exception(\"x\"); "
    "    catch "
    "      var e: Exception => do "
    "        var m: int := e?.Message; "
    "        Console.WriteLine(m); "
    "      end "
    "    end; "
    "  end Main; "
    "end Program;";

// The chained read: `e?.Message?.Length` — §7.5's chain rule ("a suffix to
// the right of a `?.` is typed at the value it meets on the path where it
// runs"), so `?.Length` runs on the member's own declared type (`string`) and
// the chain's result is `int?`. The read is looped 200× so a leak in the
// `?.` path cannot hide under the sanitizer's noise.
const char* kChainProgram =
    "module M; "
    "public class Program "
    "  public static method Main() "
    "    try "
    "      throw new Exception(\"x\"); "
    "    catch "
    "      var e: Exception => do "
    "        var n: int? := -1; "
    "        for var i in 0..<200 do "
    "          n := e?.Message?.Length; "
    "        end; "
    "        Console.WriteLine(n ?? -1); "
    "      end "
    "    end; "
    "  end Main; "
    "end Program;";

// The program's own diagnostics, as one string (the ASan / leak leg's output
// arrives as diagnostics).
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations =
        sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// ── #9980: the `?.` spelling of a §31.4 reference-typed member on a built-in
// exception receiver must be TYPED — so a wrong-typed assignment is refused.
//
// Before the fix: the program compiled clean (exit 0), the assertion found no
// diagnostic, and the program printed the message pointer's bits (`2455232`).
BEZEL_TEST(codegen_exception_nullcond_surface_type_9980,
           nullcond_message_on_builtin_exception_rejected_spec_7_5) {
    BEZEL_EXPECT_TRUE(hasError(kRepro, kNullableInitializer));
}

// ── #9980: the chained read the issue names as its second consequence —
// `e?.Message?.Length` must READ the member, not degrade to a zero-initialized
// slot behind the #2434 warning.
//
// Before the fix: the program compiled (with the #2434 warning) and printed
// `-1` (the degraded slot); with the fix it prints the message's length (`1`).
BEZEL_TEST(codegen_exception_nullcond_surface_type_9980,
           nullcond_message_chain_on_builtin_exception_reads_the_member_spec_7_5) {
    const JitResult r = runAotChecked(kChainProgram);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // The length of the message "x".
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n");
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    assertNoLeak(r);
}
