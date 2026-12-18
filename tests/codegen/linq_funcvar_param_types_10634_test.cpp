// fix #10634 (stdlib §5 / §27.1.1 / §5.1 / §27.6, v0.363): the stdlib §5 LINQ
// operator's FUNCTION-TYPED argument — the callback — is judged against the
// operator's DECLARED formal for EVERY spelling: the LAMBDA LITERAL and the
// FORMED VALUE (a function-typed variable, a method reference).
//
// THE ISSUE'S REPRO, VERBATIM. `Array<int>.Any(f)` with `f: (string) -> bool`
// compiled with NO diagnostic and then SEGFAULTED at runtime (the closure
// read the `int` element as a `string`). The row below is that program
// through the AOT path: it is now REJECTED at compile time, with a real
// source location — never a runtime crash.
//
// THE BOUNDARY CONTROLS (the second and third rows). The issue's shape in its
// ADMITTED forms — the MATCHING function-typed variable and the MATCHING
// method reference — must keep working EXACTLY as before: the predicate is
// applied, and nothing leaks over 200 iterations. These rows are the check a
// conformance corpus case cannot express (an ASan/LSan leg over a loop), so
// they are gtest rows; they are RED under a plausible wrong fix — one that
// rejects EVERY §5 callback rather than the ones that miss the formal —
// because then the program does not compile at all and the row's `ran` oracle
// fails.
//
// The rejected-shape rows live beside this one, in
// tests/sema/linq_funcvar_param_types_10634_test.cpp; the ADMITTING TWINS
// (base-green controls) are left for the conformance corpus under
// `<scratch>/probes/corpus-candidates/`.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"         // runAot / runAotChecked
#include "test_harness.hpp"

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

// §5.1's conversion sentence as the house check reports it for a call
// argument that does not convert to its formal's type — the sentence the
// USER-call path draws for the very same value.
constexpr const char* kNotConvertibleNeedle =
    "the argument `predicate` to call to `Any` has a type that is not "
    "implicitly convertible to the target type (§5.1)";

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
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

}  // namespace

// ---------------------------------------------------------------------------
// THE ISSUE'S REPRO, verbatim (issue #10634's own repro block). Pre-fix:
// `bezelc` exited 0 with no diagnostic and the program SEGFAULTED (ASan: the
// closure read the `int` element as a `string`). Post-fix: a compile error
// naming the mismatched value, in the house's own §5.1 sentence.
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_funcvar_param_types_10634_aot, issue_repro_rejected) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    var f: (string) -> bool := lambda(x: string) => x.Length > 0;
    var b := a.Any(f);
    Console.WriteLine($"{b}");
    return 0;
  end Main;
end Program;
)");
    const bezel::Diagnostic* found = nullptr;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(kNotConvertibleNeedle) != std::string::npos) {
            found = &d;
            break;
        }
    BEZEL_EXPECT_TRUE(found != nullptr);
    if (!found) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// THE BOUNDARY CONTROL: the issue's shape in its ADMITTED form — the
// MATCHING function-typed variable — still applies the predicate, and
// nothing leaks over 200 iterations.
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_funcvar_param_types_10634_aot,
           admitted_funcvar_applies_the_predicate_and_leaks_nothing) {
    auto r = runAotChecked(R"(module M;
public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0..<200 do
      total += Step();
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
  public static method Step(): int
    var a: Array<int> := [3, 1, 2];
    var f: (int) -> bool := lambda(x: int) => x > 1;
    var b := a.Any(f);
    if b then
      return 1;
    end if;
    return 0;
  end Step;
end Program;
)");
    // 200 iterations of ([3, 1, 2].Any(x > 1)) -> true -> 1 each.
    didNotCrash(r, 0, "200\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// THE SECOND BOUNDARY CONTROL: the METHOD-REFERENCE spelling in its ADMITTED
// form — the reference is formed AT the §5 formal (§27.6) and the predicate
// is applied; nothing leaks over 200 iterations either.
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_funcvar_param_types_10634_aot,
           admitted_method_reference_applies_the_predicate_and_leaks_nothing) {
    auto r = runAotChecked(R"(module M;
public class Helper
  public static method IsPos(x: int): bool
    return x > 1;
  end IsPos;
end Helper;
public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0..<200 do
      total += Step();
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
  public static method Step(): int
    var a: Array<int> := [3, 1, 2];
    var b := a.Any(Helper.IsPos);
    if b then
      return 1;
    end if;
    return 0;
  end Step;
end Program;
)");
    // 200 iterations of ([3, 1, 2].Any(x > 1)) -> true -> 1 each.
    didNotCrash(r, 0, "200\n");
    assertNoLeak(r);
}
