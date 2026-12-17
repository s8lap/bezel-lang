// fix #10667 — a generic body's `U` local at `U = string` must give back the
// `string` reference it holds when a closure captures it.
//
// SPEC (v0.361).
//   * §14.1: "an instantiation is the constructed type obtained by substituting
//     type arguments for its type parameters" — a monomorphized generic body
//     is the body with the type arguments WRITTEN IN, so a `U` local at
//     `U = string` IS a `string` local.
//   * §3.6 rule 2 / §14.4: a DERIVED type property (the element category, the
//     runtime-managed row) is evaluated PER INSTANTIATION, after substitution.
//   * §28.9: `string` is runtime-managed — "the type's lifetime is managed by
//     the runtime without user involvement" — so every reference a binding
//     takes is given back exactly once.
//   * §27.5: a closure captures the VARIABLE; the captured cell is the
//     variable's one storage, and the closure's destructor gives the cell's
//     content back.
//   * §28.3 *Bare-type-parameter returns*, clause 1: a member declared to
//     return a bare type parameter is classified at every call site,
//     instantiation and callee kind; at a runtime-managed substitution
//     (callee-side clause 1) "returning a parameter copies the value", so the
//     callee hands its caller a `string` of its own — exactly as a member
//     declared `string` does.
//
// THE DEFECT. The capture's classification of a captured LOCAL read the
// SPELLED type of the local (`U`), while the captured PARAMETER's arm has
// read the SUBSTITUTED type since #8946. At `U = string` the local's cell was
// therefore classified as an ordinary pointer: the capture took no reference
// of its own and the closure's destructor gave nothing back, so the `string`
// the callee minted for this caller (the §28.3 clause 1 read face) was
// stranded. The non-generic twin — `string` spelled throughout — is clean.
//
// ORACLE. `runAotChecked`: the strict AOT path with the generated code under
// AddressSanitizer/LeakSanitizer, so a leak is counted and an over-release
// aborts. The row loops 200 times.
//
// The row is RED on the base (r30-c1 @ a58e4fade): the program printed 690
// and LeakSanitizer reported 7290 byte(s) leaked in 400 allocation(s) — one
// `string` (a 32-byte header plus its data buffer) per call.

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program compiled, linked and ran to completion with the exact output,
// and neither AddressSanitizer nor the §28.9 over-release check fired.
void ranWith(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes (LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0).
void assertNoLeak(const JitResult& r) {
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// ---------------------------------------------------------------------------
// The issue's literal repro: a GENERIC method body's `U` local, bound from a
// `U`-typed +1 read (`b.Get()` over `B<U>`) and CAPTURED by a lambda, leaks
// the string at `U = string`; the non-generic twin is clean.
//
// §14.1 (the instantiation is the body with the type arguments written in),
// §28.3 clause 1 (the bare-type-parameter return is a +1 read face at a
// runtime-managed substitution), §27.5 (the closure captures the variable),
// §28.9 (a `string` is runtime-managed).
//
// RED on the base: 7290 byte(s) leaked in 400 allocation(s) over 200 calls.
// ---------------------------------------------------------------------------
BEZEL_TEST(generic_type_param_string_captured_local_leak_10667,
           issue_10667_literal_repro_spec_14_1_28_3_clause_1_27_5_28_9) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B<T>\n"
        "  protected _v: T;\n"
        "  public constructor(v: T) _v := v; end constructor;\n"
        "  public method Get(): T\n"
        "    return _v;\n"
        "  end Get;\n"
        "end B;\n"
        "public class Program\n"
        "  static method F<U>(b: B<U>): U\n"
        "    var q := b.Get();\n"
        "    var f: () -> U := lambda() => q;\n"
        "    return f();\n"
        "  end F;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var d := new B<string>(s);\n"
        "      t := t + Program.F<string>(d).Length;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    ranWith(r, "690\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// The reviewer's BOUNDARY row: the same captured `U` local, but a capturing
// lambda REASSIGNS it from the enclosing body's parameter (`q := x` INSIDE
// the lambda body). The write reaches the CAPTURE CELL through the closure,
// and the closure's store path reads the SPELLED type of the local (`U`),
// not the substituted one (§14.1) — so at `U = string` the cell ends up
// holding a BORROWED value.
//
// RED on the round-1 tip (the substitution without the decline): the cell's
// content is released by the environment destructor although nobody took a
// reference to it — `bezel: fatal: refcount over-release (string)`, the
// process aborts and the program prints NOTHING. The reviewer's `c3v3` twin
// (`return x` instead of `return b.Get()`) is a heap-use-after-free there.
//
// The row asserts NO CRASH and the EXACT output — and NOT a leak count: the
// shape's base behaviour is a BOUNDED LEAK (the cell is classified as an
// ordinary pointer: the capture takes no reference of its own and the
// environment destructor gives nothing back), and the row is the boundary
// control that says "the leak may stay, the crash may not".
// ---------------------------------------------------------------------------
BEZEL_TEST(generic_type_param_string_captured_local_leak_10667,
           captured_local_reassigned_inside_lambda_no_over_release_14_1_27_5) {
    JitResult r = bezel::test::runAotChecked(
        "module M;\n"
        "public class B<T>\n"
        "  protected _v: T;\n"
        "  public constructor(v: T) _v := v; end constructor;\n"
        "  public method Get(): T\n"
        "    return _v;\n"
        "  end Get;\n"
        "end B;\n"
        "public class Program\n"
        "  static method R<U>(b: B<U>, x: U): U\n"
        "    var q := b.Get();\n"
        "    var f: () -> U := lambda() => do q := x; return q; end;\n"
        "    var a := f();\n"
        "    return b.Get();\n"
        "  end R;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      using var d := new B<string>(s);\n"
        "      t := t + Program.R<string>(d, \"zz\" + i.ToString()).Length;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    // The program ran to completion and printed exactly this — an abort
    // (the over-release) truncates the output, so the output IS the
    // no-crash oracle here.
    BEZEL_EXPECT_EQ(r.stdoutText, "690\n");
    const std::string text = diagnosticText(r);
    // No sanitizer memory error (a use-after-free or a SEGV) and no §28.9
    // over-release — the two shapes the round-1 tip turned this leak into.
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}
