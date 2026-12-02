// Codegen / ownership — an `if`-expression (or `case`-expression) whose
// branch / arm is a §7.4-NARROWED READ joins a NON-NULLABLE value, so the
// result's ownership is the §28.3 arm-meet of a non-nullable `string` — the
// per-branch retain (#1948/#1951) and the consumer's transfer. Issue #6698.
//
// Spec: §7.4 / §7.11 / §12.7 / §22.6 (v0.361) — a narrowed read is of its
// non-nullable type; §20 (the `if` expression's common type), §19 / §19.2
// (the `case` expression's left fold and its arms); §28.3 *Producers*
// ("`v1 if c else v2` … the result is the meet of the arms"), §28.9
// (runtime-managed `string` refcount discipline).
//
// WHY A LEAK ROW. Before the fix the §20 join of `string` and `string?` was
// `string?`, so the result took the NULLABLE `string?` path; after it the
// result is a non-nullable `string` and takes the §28.3 producer path (the
// branch is retained to +1 in its own block and the consumer transfers the
// merged value). The ownership of the merged value therefore changes with the
// typing fix, and a wrong mint here is a leak (or a double-free).
//
// OBSERVABILITY. `runAotChecked` links + runs the generated code under
// ASan/LSan; a leaked string (or a double-free / use-after-free from
// over-releasing the borrow arm) flips `r.ran` to false. The program loops
// 200 times so a per-iteration leak is unmissable, and the printed total
// pins the VALUE the narrowed branch produced.

#include <string>

#include "support/aot_support.hpp"   // runAotChecked — AOT + ASan/LSan
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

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
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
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

// (A) The `if`-expression branch. `s` holds a FRESH owned `string` (the
// interpolation mints one per iteration, so a per-iteration leak is
// amplified 200x); it is narrowed non-null by its declaration's initializer
// and by the `if s <> null` test, so the branch `s` is of the non-nullable
// `string` and the §20 join is a non-nullable `string`.
//
// The printed total is the sum of the 200 branch values' lengths: "ab" plus
// the decimal rendering of the loop counter (3 for 1..9, 4 for 10..99, 5 for
// 100..200) = 9*3 + 90*4 + 101*5 = 892.
//
// RED on the base: the program is REJECTED — the join was `string?` and the
// `t.Length` member access on it is the §7.4 error.
const char* kNarrowedStringBranch =
    "module M; public class Program "
    "  public static method Main(): int "
    "    var total := 0; "
    "    for var i in 1..200 do "
    "      var s: string? := $\"ab{i}\"; "
    "      if s <> null then "
    "        var t := (if true then s else \"zz\"); "
    "        total := total + t.Length; "
    "      end; "
    "    end; "
    "    Console.WriteLine(total); "
    "    return 0; "
    "  end Main; "
    "end Program;";

// (B) The `case`-expression arm — the same §19 left fold, and the same
// §28.3 arm-meet on the result. Same loop, same total (892).
const char* kNarrowedStringCaseArm =
    "module M; public class Program "
    "  public static method Main(): int "
    "    var total := 0; "
    "    for var i in 1..200 do "
    "      var s: string? := $\"ab{i}\"; "
    "      if s <> null then "
    "        var t := (case s of \"zz\" => \"zz\", _ => s); "
    "        total := total + t.Length; "
    "      end; "
    "    end; "
    "    Console.WriteLine(total); "
    "    return 0; "
    "  end Main; "
    "end Program;";

}  // namespace

// =====================================================================
// (A) The `if`-expression branch — the merged value is owned exactly once.
// §20 / §28.3 / §28.9.
// =====================================================================
BEZEL_TEST(codegen_narrowed_branch_string_result_leak_6698,
           narrowed_string_if_branch_result_is_leak_free_spec_28_3) {
    JitResult r = runAotChecked(kNarrowedStringBranch);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);        // compiled + LSan-clean
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "892\n");
    assertNoLeak(r);
}

// =====================================================================
// (B) The `case`-expression arm — the same arm-meet, the same ownership.
// §19.2 / §28.3 / §28.9.
// =====================================================================
BEZEL_TEST(codegen_narrowed_branch_string_result_leak_6698,
           narrowed_string_case_arm_result_is_leak_free_spec_19_2) {
    JitResult r = runAotChecked(kNarrowedStringCaseArm);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);        // compiled + LSan-clean
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "892\n");
    assertNoLeak(r);
}
