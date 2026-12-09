// Regression tests for #10052 — a §27.6 method REFERENCE formed over a
// receiver whose type is a BARE TYPE PARAMETER (`where T: IA, IB`) could not
// be lowered at all: codegen rejected the reference with a substitution-site
// diagnostic that names a member the program DOES have.
//
// THE DEFECT (MEASURED on this fix's parent, r30-c1 @ 96d960296).
//
// §14.2 (v0.361): "Inside the generic body, T's surface includes IFoo's
// members", for EVERY bound — so `where T: IA, IB` puts IA's members AND IB's
// members on `T`'s surface, and §27.6 (v0.361) resolves the reference "by
// target type" over "the candidate set the corresponding call would have"
// (§22.6). The SEMANTIC half of that was already in r30-c1 (commit c64b427d4,
// "narrow #10052: a §27.6 method reference through a bare type parameter ranks
// over the union of every bound's overloads"), so the reference FORMED.
//
// It could not be LOWERED. `Emitter::fieldAddr`
// (src/codegen/LlvmBackend_Layout.cpp) answers the address of a member-access
// READ; a §27.6 method reference is a member access in VALUE position, so it
// reaches `fieldAddr` too. The member is a METHOD, so `storageMemberOf`
// answers null, and the #2445 substitution-site check then reported
//
//   no member `Get` on substituted type `Impl` for type parameter `T`; the
//   member is not part of `Impl`'s documented surface, or add a `where T:
//   <constraint>` that provides this member (§14.2, #2445)
//
// — a FALSE POSITIVE: sema had resolved the member (the bound puts it on `T`'s
// surface), and the §27.6 method-reference path (CG60 / `makeMethodThunk`) is
// what lowers the reference. The check's own comment already says it is "NOT
// fired for a `ma.member` that names a non-storage member (a method, …)";
// the premise just never held for a method reached through a bare type
// parameter.
//
//   the issue's repro:  REJECTED (the diagnostic above) — expected `x!`
//
// THE FIX — one guard in `fieldAddr`: when the member access's sema symbol is
// a `sema::MethodSymbol`, the member is a METHOD, the #2445 "no member"
// premise is false, and `fieldAddr` returns null so the §27.6 path lowers the
// reference. A member that is genuinely ABSENT is still rejected — by SEMA,
// at the declaration site ("no member `X` on bare type parameter `T`: a bare
// type parameter exposes only the members its constraints establish
// (§3.6 rule 2 / §14.2)"), which is where it is rejected today.
//
// ORACLE: the strict AOT path. ROW 1 is a `runAot` row (the program's own
// output and exit value). ROW 2 is a `runAotChecked` row — the checked AOT
// oracle the neighbouring §27.6 rows use (#9505 / #9442 / #9492) — with the
// AddressSanitizer pass over the GENERATED module and LeakSanitizer at exit,
// so every row that runs the sanitizer leg asserts the program's own output
// and exit value as well as the leak count, and a silent wrong-value
// lowering cannot pass. ROW 2 LOOPS (200 iterations inside the program) so a
// per-capture leak cannot hide under the sanitizer's noise.
//
// FAIL-WITHOUT / PASS-WITH. Both rows below are RED on the base (r30-c1 @
// 96d960296 — the program is REJECTED, so it never runs and never prints) and
// GREEN with the fix. The other shapes of the issue (the `(int) -> int`
// target, the same-identity merge, the bound chain, the single-bound variant
// and the genuinely-absent member) are in the lane's probe directory under
// `corpus-candidates/`, not here.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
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

// The program ran to completion: it compiled, it exited normally with the
// program's own exit code and the exact expected output. This is the
// `runAot` row's oracle — the strict AOT path, no sanitizer leg (the
// sanitizer assertions live in `didNotCrash`, which the `runAotChecked` row
// uses).
void expectRan(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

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

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

// The issue's program, as a string. Two interfaces declare a same-named
// member with DIFFERENT signatures, so the §27.6 reference has a real
// overload choice to make: the target type `(string) -> string` selects IB's
// `Get(s: string): string` (§22.6 / §27.6), the second bound's member.
//
// `D` is spelled with the loop count as a parameter so ROW 1 and ROW 2 share
// one program shape.
std::string issueProgram(const char* body) {
    return std::string(
        "module M; import System;\n"
        "public interface IA\n"
        "  method Get(n: int): int;\n"
        "end IA;\n"
        "public interface IB\n"
        "  method Get(s: string): string;\n"
        "end IB;\n"
        "public class Impl: IA, IB\n"
        "  public constructor() end constructor;\n"
        "  public method Get(n: int): int\n"
        "    return n + 1;\n"
        "  end Get;\n"
        "  public method Get(s: string): string\n"
        "    return s + \"!\";\n"
        "  end Get;\n"
        "end Impl;\n"
        "public class Prog\n"
        "  static method D<T>(e: T): string where T: IA, IB\n"
        "    var f: (string) -> string := e.Get;\n"
        "    return f(\"x\");\n"
        "  end D;\n"
        "  public static method Main()\n") + body +
           "  end Main;\n"
           "end Prog;\n";
}

}  // namespace

// ---- ROW 1: the issue's own repro ------------------------------------------
//
// §14.2 / §22.6 / §27.6 (v0.361): the reference over `where T: IA, IB`
// resolves to IB's `Get(s: string): string` (the target type decides), and
// the program prints `x!`.
//
// RED on the base (r30-c1 @ 96d960296): the program is REJECTED by codegen
// with "no member `Get` on substituted type `Impl` for type parameter `T` …
// (§14.2, #2445)" — it never runs, so the stdout is empty and the exit code
// is the compiler's. GREEN with the fix: "x!".
BEZEL_TEST(bound_method_ref_type_param_bounds_10052,
           method_reference_over_a_type_parameter_resolves_to_the_second_bounds_overload_spec_27_6_14_2) {
    const std::string source = issueProgram(
        "    using var a := new Impl();\n"
        "    Console.WriteLine(D<Impl>(a));\n");
    expectRan(runAot(source), 0, "x!\n");
}

// ---- ROW 2: the same shape, 200 iterations ---------------------------------
//
// The §27.6 capture of the receiver must leave nothing behind: 200 captures
// of 200 receiver instances, each invocation producing a fresh `string`
// payload, must be leak-free and must print the same value 200 times.
//
// RED on the base (r30-c1 @ 96d960296): the program is REJECTED, so it never
// runs. GREEN with the fix: "400" (200 × the length of "x!") and LSan clean.
BEZEL_TEST(bound_method_ref_type_param_bounds_10052,
           method_reference_over_a_type_parameter_looped_is_leak_free_spec_27_6_28_9) {
    const std::string source = issueProgram(
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      using var a := new Impl();\n"
        "      total := total + D<Impl>(a).Length;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n");
    expectClean(runAotChecked(source), 0, "400\n");
}
