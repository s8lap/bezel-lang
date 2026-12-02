// Sema — #10175 / §26.5.1 *Specificity ordering* (v0.361).
//
// THE DEFECT. §26.5.1: "For receiver type R, specificity ranks the applicable
// candidates: extension members of the called name that match the call's arity
// and argument types, from blocks whose head matches R (step 2 of §26.5), with
// block-level `where` clauses satisfied by the arguments inferred from the
// receiver. A `where` clause is an *applicability* filter, never a ranking
// signal."
//
// The compiler's applicability filter (#3336's `extWhereClauseProvablyViolated`)
// is a SILENT drop of a block whose `where` clause is provably violated at the
// receiver's instantiation — and it ran BEFORE the §26.5.1 ranking, so a
// filtered block never entered the ranking at all. But one shape DEFERRED: a
// PRIMITIVE argument against a BUILTIN interface bound
// (`groundSatisfiesTypeBound`'s primitive arm deferred "it may conform via a
// shape not modeled here" — but the shape IS modeled: stdlib §2.19's static
// abstractions and stdlib §9.1–§9.6's instance interfaces).
//
// So for the issue's receiver, `extension Array<E> where E: INumber<E>` was
// admitted as a CANDIDATE for an `Array<string>` receiver (`string` is no
// `INumber`, so the clause is NOT satisfied), it BEAT the applicable
// `extension IEnumerable<E>` by specificity, and the call answered the wrong
// block.
//
// MEASURED pre-fix (r30-c1): the issue's repro printed `array-number` (exit 0,
// no diagnostic); expected `enumerable`. The lambda-argument variant printed
// `arr`; expected `enum`.
//
// ORACLE. `runAot`. Every row asserts EXACT stdout, the exit code and no
// leak; the call runs 200× inside the program so a per-call leak would show.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAot;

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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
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
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// The issue's repro: two extension blocks, the FIRST with a block-level
// `where E: INumber<E>` clause that an `Array<string>` receiver does NOT
// satisfy, the second (the applicable one) without a clause.
//
// The `Main` runs the call 200× and prints the LAST result, so a per-call
// leak in the selected extension member would show as a leak.
std::string whichProgram() {
    return "module M10175; "
           "import System; "
           "import System.Collections.Generic; "
           "extension Array<E> where E: INumber<E> "
           "  public method Which(): string return \"array-number\"; end Which; "
           "end extension; "
           "extension IEnumerable<E> "
           "  public method Which(): string return \"enumerable\"; end Which; "
           "end extension; "
           "public class Prog "
           "  public static method Main(): int "
           "    var last: string := \"\"; "
           "    for var i in 0..<200 do "
           "      var xs: Array<string> := [\"ab\"]; "
           "      last := xs.Which(); "
           "    end for; "
           "    Console.WriteLine(last); "
           "    return 0; "
           "  end Main; "
           "end Prog;";
}

// The lambda-argument variant: the SAME two blocks, reached through a call
// whose SECOND argument is a lambda. The two blocks' members have the SAME
// signature (`f: (string, U) -> R`) and differ only in the BODY's argument,
// so the printed value names the block that §26.5.1 selected — the block-level
// `where` clause is the ONLY difference between them.
//
// §26.5.1 reads the clause "satisfied by the arguments inferred from the
// receiver": for `Array<string>` the inferred argument is `string`, which
// satisfies no `INumber` clause, so the `Array` block is NOT a candidate and
// the `IEnumerable` block answers.
std::string twoProgram() {
    return "module M10175; "
           "import System; "
           "import System.Collections.Generic; "
           "extension Array<E> where E: INumber<E> "
           "  public method Two<U, R>(u: U, f: (string, U) -> R): R "
           "    return f(\"arr\", u); "
           "  end Two; "
           "end extension; "
           "extension IEnumerable<E> "
           "  public method Two<U, R>(u: U, f: (string, U) -> R): R "
           "    return f(\"enum\", u); "
           "  end Two; "
           "end extension; "
           "public class Prog "
           "  public static method Main(): int "
           "    var xs: Array<string> := [\"ab\"]; "
           "    var last: string := \"\"; "
           "    for var i in 0..<200 do "
           "      last := xs.Two(10, lambda(e, u): string => e).ToString(); "
           "    end for; "
           "    Console.WriteLine(last); "
           "    return 0; "
           "  end Main; "
           "end Prog;";
}

}  // namespace

// THE ISSUE'S OWN REPRO. The `where E: INumber<E>` block is not a candidate
// for an `Array<string>` receiver, so the applicable `extension IEnumerable<E>`
// block answers.
//
// MEASURED pre-fix (r30-c1): stdout `array-number`; expected `enumerable`.
BEZEL_TEST(extension_where_clause_applicability_10175,
           unsatisfied_where_clause_is_not_a_candidate_spec_26_5_1) {
    JitResult r = runAot(whichProgram());
    didNotCrash(r, 0, "enumerable\n");
    assertNoLeak(r);
}

// THE LAMBDA-ARGUMENT VARIANT. The call's second argument is a lambda; the
// selected block is named by the value the lambda receives.
//
// MEASURED pre-fix (r30-c1): stdout `arr`; expected `enum`.
BEZEL_TEST(extension_where_clause_applicability_10175,
           lambda_argument_call_takes_the_applicable_block_spec_26_5_1) {
    JitResult r = runAot(twoProgram());
    didNotCrash(r, 0, "enum\n");
    assertNoLeak(r);
}
