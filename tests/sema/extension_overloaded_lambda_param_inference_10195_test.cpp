// Sema — §26.5 rule 2 / §26.5.1 / §22.5 / §22.6 / §27.4 / #10195: a lambda
// argument whose PARAMETER types are INFERRED (only its RETURN type is
// ascribed) is left UNTYPED when the generic extension member's NAME is
// overloaded across two extension blocks that BOTH match the receiver.
//
// THE RULE. §26.5 rule 2 sends the search for `x.Foo(args)` to "extension
// blocks on `x`'s type, base types, or implemented interfaces", and §26.5.1
// ranks "the extension members of the called name that match the call's arity
// and argument types, from blocks whose head matches R" by the specificity of
// the RECEIVER-SUBSTITUTED head — so the receiver selects ONE block and the
// call has ONE candidate member. §22.6 *Lambda-literal arguments* then says:
// "The lambda's parameters take the candidate's (substituted) parameter types
// (§27.4)", and §27.4 types the lambda's body against them. §14.5 phase 2 is
// the machinery that does it: the bindings phase 1 established are
// substituted into the lambda's parameter's function type and the lambda's
// parameters take those types.
//
// THE DEFECT (#10195, MEASURED on the base r30-c1). The call-argument
// visitor in `ExprTC` (src/sema/ExprTypecheck_Exprs.cpp) stood §14.5 phase 2
// down whenever the callee's NAME was declared more than once. For an
// extension member the name-uniqueness test counted EVERY same-named member
// in EVERY extension block of the module and the imports — not the §26.5
// CANDIDATE SET, which is the blocks whose head matches the receiver. So a
// call whose receiver selected exactly ONE block was refused phase 2 whenever
// ANOTHER block elsewhere declared a member of the same name, and the
// lambda's parameters were left UNTYPED:
//
//   * the body silently read the placeholder — `e.Length` and `u` both read
//     0 — so the program printed 0 instead of 12, with no diagnostic;
//   * the sibling spelling whose body RETURNS its first parameter reached
//     codegen with an untyped parameter and aborted: "codegen error: IR
//     verification failed (malformed IR emitted)".
//
// The same program with ONE extension block is clean (it printed 12), so the
// defect needs the name to be overloaded across blocks; it is not a property
// of the return-ascribed lambda alone.
//
// The rows below are RED on the base r30-c1 and GREEN with the fix.
//
// The BOUNDARY CONTROL (the §26.5.1 ambiguity tie) is GREEN on the base as
// well — the base rejects the tie too, with §26.5 rule 4's ambiguity
// diagnostic — so it is a boundary control, not a red-on-base row: it is RED
// under the plausible wrong fix that types the lambda against ONE of the two
// tied blocks (turning the ambiguity into a silent pick). It travels as a
// conformance-corpus candidate as well.

#include <string>
#include <string_view>

#include "sema/ExprTypecheck.hpp"
#include "sema/Symbol.hpp"
#include "sema/TypeResolution.hpp"
#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/sema_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The sema-only harness the neighbouring rejection rows use: parse, resolve
// types, typecheck expressions — the diagnostics are the result.
bezel::test::SemaResult parseSemaAll(std::string_view src) {
    auto r = bezel::test::parseAndCollect(src);
    if (r.sourceFile && r.ctx) {
        bezel::sema::resolveTypes(*r.sourceFile, *r.ctx);
        bezel::sema::typecheckExpressions(*r.sourceFile, *r.ctx);
    }
    return r;
}

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the checked AOT harness embeds in the diagnostic message when ASan / LSan
// fires (the pattern the neighbouring leak rows use).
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
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// The issue's repro, VERBATIM: two extension blocks that BOTH match the
// `Array<string>` receiver (`Array<T>` is a subtype of `IEnumerable<T>`, so
// §26.5.1's specificity picks the `Array` block), each declaring `Two` with
// the same name, arity and own type parameters. The lambda's RETURN type is
// ascribed (`: int`); its PARAMETER types are inferred.
const char* kTwoBlocksAscribedInt = R"bzl(module M;
import System;
import System.Collections.Generic;
extension Array<E>
  public method Two<U, R>(u: U, f: (E, U) -> R): R return f(this[0], u); end Two;
end extension;
extension IEnumerable<E>
  public method Two<U, R>(u: U, f: (string, U) -> R): R return f("enum", u); end Two;
end extension;
public class Program public static method Main(): int
  var xs: Array<string> := ["ab"];
  Console.WriteLine(xs.Two(10, lambda(e, u): int => e.Length + u).ToString());
  return 0; end Main; end Program;
)bzl";

// The issue's SECOND shape, verbatim: the same program with a lambda that
// RETURNS its first parameter (`e: string`, `u: int` are the `Array` block's
// substituted parameter types). On the base this reached codegen with an
// untyped parameter and aborted with an IR verification failure.
const char* kTwoBlocksAscribedString = R"bzl(module M;
import System;
import System.Collections.Generic;
extension Array<E>
  public method Two<U, R>(u: U, f: (E, U) -> R): R return f(this[0], u); end Two;
end extension;
extension IEnumerable<E>
  public method Two<U, R>(u: U, f: (string, U) -> R): R return f("enum", u); end Two;
end extension;
public class Program public static method Main(): int
  var xs: Array<string> := ["ab"];
  Console.WriteLine(xs.Two(10, lambda(e, u): string => e).ToString());
  return 0; end Main; end Program;
)bzl";

// THREE blocks that all match the receiver: `Array<E>`, `IList<E>` and
// `IEnumerable<E>` (stdlib §4.1: `Array<T>: IList<T>`, `IList<T>: ICollection<T>`,
// `ICollection<T>: IReadOnlyCollection<T>`, and all of them enumerate). The
// most specific head wins (§26.5.1) — `Array<string>` — so the lambda's `e`
// is the element type and the program prints 12.
const char* kThreeBlocks = R"bzl(module M;
import System;
import System.Collections.Generic;
extension Array<E>
  public method Two<U, R>(u: U, f: (E, U) -> R): R return f(this[0], u); end Two;
end extension;
extension IList<E>
  public method Two<U, R>(u: U, f: (string, U) -> R): R return f("ilist", u); end Two;
end extension;
extension IEnumerable<E>
  public method Two<U, R>(u: U, f: (string, U) -> R): R return f("enum", u); end Two;
end extension;
public class Program public static method Main(): int
  var xs: Array<string> := ["ab"];
  Console.WriteLine(xs.Two(10, lambda(e, u): int => e.Length + u).ToString());
  return 0; end Main; end Program;
)bzl";

// The SAME defect with a DEFAULTED formal in the winning member: §22.5
// ("Every parameter that declares no default must be bound") makes the
// member applicable at the call's arity of 2, and §22.5's arity shadow is
// what the §26.5 lookup's own per-call arity filter runs (#9519) — so the
// block still contributes that member, and the lambda's parameters still take
// the SUBSTITUTED parameter types.
const char* kTwoBlocksDefaultedFormal = R"bzl(module M;
import System;
import System.Collections.Generic;
extension Array<E>
  public method Two<U, R>(u: U, f: (E, U) -> R, extra: int := 0): R return f(this[0], u); end Two;
end extension;
extension IEnumerable<E>
  public method Two<U, R>(u: U, f: (string, U) -> R, extra: int := 0): R return f("enum", u); end Two;
end extension;
public class Program public static method Main(): int
  var xs: Array<string> := ["ab"];
  Console.WriteLine(xs.Two(10, lambda(e, u): int => e.Length + u).ToString());
  return 0; end Main; end Program;
)bzl";

// THE BOUNDARY CONTROL — a §26.5.1 TIE: two extension blocks over the SAME
// head, each declaring `Two`. §26.5.1: "candidates with identical
// substituted heads never auto-rank", so rule 4 of §26.5 produces the
// ambiguity error and the call resolves to NO candidate — the fix must not
// turn that into a silent pick. Unchanged on the base and on the tip.
const char* kSameHeadTie = R"bzl(module M;
import System;
import System.Collections.Generic;
extension IEnumerable<E>
  public method Two<U, R>(u: U, f: (string, U) -> R): R return f("enum-a", u); end Two;
end extension;
extension IEnumerable<E>
  public method Two<U, R>(u: U, f: (string, U) -> R): R return f("enum-b", u); end Two;
end extension;
public class Program public static method Main(): int
  var xs: Array<string> := ["ab"];
  Console.WriteLine(xs.Two(10, lambda(e, u): int => e.Length + u).ToString());
  return 0; end Main; end Program;
)bzl";

}  // namespace

// ROW 1 — the issue's FIRST shape, verbatim. Base: stdout "0", exit 0, NO
// diagnostic (the lambda's parameters were left untyped, so `e.Length` and
// `u` both read 0). Fixed: stdout "12".
BEZEL_TEST(sema_extension_overloaded_lambda_param_inference_10195,
           issue_repro_wrong_value_shape) {
    auto r = runAot(kTwoBlocksAscribedInt);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "12\n");
}

// ROW 2 — the issue's SECOND shape, verbatim. Base: the program is ACCEPTED
// by sema and then codegen aborts with "codegen error: IR verification
// failed (malformed IR emitted)". Fixed: stdout "ab".
BEZEL_TEST(sema_extension_overloaded_lambda_param_inference_10195,
           issue_repro_ir_verification_shape) {
    auto r = runAot(kTwoBlocksAscribedString);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "ab\n");
}

// ROW 3 — THREE blocks that all match the receiver: the most specific head
// still wins (§26.5.1) and the lambda is typed against the CHOSEN block's
// member. Base: stdout "0". Fixed: stdout "12".
BEZEL_TEST(sema_extension_overloaded_lambda_param_inference_10195,
           three_block_overload_picks_the_most_specific_block) {
    auto r = runAot(kThreeBlocks);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "12\n");
}

// ROW 4 — the same defect with a DEFAULTED formal in the winning member
// (§22.5's arity shadow). Base: stdout "0". Fixed: stdout "12".
BEZEL_TEST(sema_extension_overloaded_lambda_param_inference_10195,
           defaulted_formal_does_not_disable_the_inference) {
    auto r = runAot(kTwoBlocksDefaultedFormal);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "12\n");
}

// ROW 5 — the ASan / leak leg over a loop of 200 calls (the neighbouring
// rows' recipe: a leak repro that runs once can hide under the sanitizer's
// noise). Base: stdout "0" (so red there too). Fixed: "2400" (200 × 12)
// and no leak.
BEZEL_TEST(sema_extension_overloaded_lambda_param_inference_10195,
           two_extension_blocks_call_leaks_nothing_over_a_loop) {
    auto r = runAotChecked(R"bzl(module M;
import System;
import System.Collections.Generic;
extension Array<E>
  public method Two<U, R>(u: U, f: (E, U) -> R): R return f(this[0], u); end Two;
end extension;
extension IEnumerable<E>
  public method Two<U, R>(u: U, f: (string, U) -> R): R return f("enum", u); end Two;
end extension;
public class Program public static method Main(): int
  var total := 0;
  for var i in 0..<200 do
    var xs: Array<string> := ["ab"];
    total := total + xs.Two(10, lambda(e, u): int => e.Length + u);
  end for;
  Console.WriteLine(total.ToString());
  return 0; end Main; end Program;
)bzl");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 200 iterations × (`"ab".Length` + 10) = 200 × 12.
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("2400\n"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}

// ROW 6 — THE BOUNDARY CONTROL: a §26.5.1 TIE (two blocks over the SAME
// head) must still be REJECTED with §26.5 rule 4's ambiguity diagnostic
// naming both blocks — the fix must not turn the ambiguity into a silent
// pick. GREEN on the base (the base rejects it too) and green on the tip;
// RED under the plausible wrong fix that types the lambda against ONE of the
// two tied blocks.
BEZEL_TEST(sema_extension_overloaded_lambda_param_inference_10195,
           same_head_extension_tie_is_still_rejected) {
    auto r = parseSemaAll(kSameHeadTie);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    bool found = false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.message.find("ambiguous extension member") != std::string::npos &&
            d.message.find("Two") != std::string::npos &&
            d.message.find("§26.5 rule 4") != std::string::npos)
            found = true;
    }
    BEZEL_EXPECT_TRUE(found);
}
