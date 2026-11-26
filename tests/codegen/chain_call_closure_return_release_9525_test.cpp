// Regression tests for issue #9525 — a CHAIN call whose CALLEE is itself a
// call (`Mk2()()`) minted its 64 B closure cell and nothing ever released it:
// one cell leaked per call, in EVERY position.
//
// THE DEFECT.
//
// §27.5 (v0.360) lets a method return a function value, and §28.9 (v0.360)
// puts a function value's backing object under the runtime's lifetime,
// verbatim:
//
//   "Runtime management governs the *function value itself* — the
//    heap-allocated closure object that backs it — and relaxes nothing about
//    the values the closure captures"
//
// so the cell a closure-returning call hands back is a +1 the CALLER owns.
//
// `Mk2(): () -> (int) -> int` returns a closure. `Mk2()` PRODUCES that
// closure and `Mk2()()` INVOKES it, so the chain call's RESULT is the closure
// the invoked closure's body produced — a fresh cell the chain call's caller
// owns, discharged at the end of the full expression in which it is produced
// (§28.3.11) or at the scope end of the local it is bound to (§28.9).
//
// But the two narrow recognizers that know a call hands back exactly +1 for
// the closure cell BOTH require a specific CALLEE shape:
//
//   * `isUserMethodClosureReturnCall` — a call to a user-defined,
//     locally-compiled method whose DECLARED return type is a function type
//     (§27.5 / §28.9: the callee mints exactly +1 on return);
//   * `isLambdaClosureReturnCall` — a call through a lambda-typed local or
//     parameter (and the immediately-invoked lambda twin), whose body shape is
//     statically known to mint +1.
//
// `Mk2()()`'s callee is a CALL, so NEITHER matched, and the chain's result
// was invisible to every "does this expression own a +1 closure?" consumer
// site: the local's scope-end release, the discarded-statement discharge, the
// `_ :=` discard, the console discharge, the index-argument release, the
// closure slot's producer set, and the §27.7.1 comparison's operand
// discharge.
//
// MEASURED on the base (r30-c1 @ a2cd4bf2e), `bezelc --sanitize=address`
// (LeakSanitizer at exit), over 200 iterations:
//
//   `var f := Mk2()();`               -> "SUMMARY: AddressSanitizer: 12800
//                                        byte(s) leaked in 200 allocation(s)."
//   `if Mk2()() = g then …`          -> 12800 B / 200
//   `_ := Mk2()();`                   -> 12800 B / 200
//   `var f := Mk3()()();`             -> 12800 B / 200
//   `var f := Mk2(3)();`              -> 12800 B / 200
//   `var g := Mk2(); var f := g();`   -> CLEAN (the named-local twin)
//
// WHICH CELL LEAKS (MEASURED with `nm` + `objdump` on the ASan binary):
// `bz$M.Program$Mk2` does the `calloc` of the OUTER cell and loads `lam$0`
// as its `fn_ptr`, so the outer cell is the chain call's CALLEE TEMPORARY —
// and it IS released (the chain-call lowering's own release). The leaked
// allocation is in `lam$0`, the invoked closure's BODY: that is the chain
// call's RESULT, the cell nobody discharged.
//
// THE FIX. The chain shape joins the producer set the two narrow recognizers
// establish: `isChainClosureReturnCall` recognises a call whose callee is
// itself a call, and BOTH narrow recognizers DELEGATE to it, so every site
// that asks that pair — the local's scope-end release, the discarded
// statement, the `_ :=` discard, the console discharge, the index-argument
// release, the closure slot's producer set and the §27.7.1 comparison's
// operand discharge — covers the chain without a second edit at each.
//
// NO OVER-RELEASE. The gate is the EXPRESSION'S SHAPE, never its value: only
// a CALL whose callee is a CALL can match, so a NAMED LOCAL, a field, a
// parameter or an alias — which owns its own reference and discharges it at
// its scope end — can NEVER match, and the chain cannot double-free it. The
// named-local twin row asserts that.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. `runAot` CANNOT
// be the oracle here: it does not set `opts.sanitizeAddress`, so the leak
// would go unreported and every row would be green on the base — pinning
// nothing (lane-contract §5 requires the checked oracle for disposal /
// ownership work). The rows LOOP (200 iterations inside the program), so the
// leak cannot hide under the sanitizer's noise.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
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
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

// The program under test: `members` is the class's extra members and
// `mainBody` the body of `Main`.
std::string program(const std::string& members, const std::string& mainBody) {
    return R"BZL(
module M;
public class Program
)BZL" + members + R"BZL(
  public static method Main(): int
)BZL" + mainBody + R"BZL(
  end Main;
end Program;
)BZL";
}

// The closure-returning METHOD whose result is ITSELF a closure — the
// chain-call callee. §27.5's "a method may return a function value", and the
// returned function type's result is a function type too, so the chain call
// `Mk2()()` invokes that closure and hands back a closure of its own.
//
// The DECLARED return type is `() -> (int) -> int`: the callee closure's own
// result type is `(int) -> int`, a CONCRETE function type, so the invoked
// closure's return site is the ReturnStmt closure retain and the chain's
// result is exactly +1 for the caller (§28.9).
const char* kChainCalleeMember =
    "  static method Mk2(): () -> (int) -> int =>\n"
    "    lambda(): (int) -> int => lambda(x: int) => x * 3;\n";

// The chain-call callee under a second name — the same shape as
// `kChainCalleeMember`, so a row can name the method it chains through.
const char* kChainCalleeMemberAlt =
    "  static method Mk(): () -> (int) -> int =>\n"
    "    lambda(): (int) -> int => lambda(x: int) => x * 3;\n";

// The chain of chains: `Mk3()()()` invokes a closure whose own result is a
// closure, whose own result is a closure again.
const char* kChainOfChainsMember =
    "  static method Mk3(): () -> () -> (int) -> int =>\n"
    "    lambda(): () -> (int) -> int =>\n"
    "      lambda(): (int) -> int => lambda(x: int) => x * 3;\n";

// The closure-returning METHOD whose result is a plain closure — the
// NOT-chain sibling of the chain callee above (`isUserMethodClosureReturnCall`
// already recognised it).
const char* kClosureReturningMember =
    "  static method Mk(): (int) -> int => lambda(x: int) => x * 3;\n";

// The loop body: 200 iterations of one statement, counting the iterations.
// Every row loops 200 times, so a per-call leak cannot hide under the
// sanitizer's noise.
std::string loopBody(const std::string& statement) {
    return "    var t := 0;\n"
           "    for var i in 0 ..< 200 do\n"
           "      " + statement + "\n"
           "      t := t + 1;\n"
           "    end for;\n"
           "    Console.WriteLine(t);\n"
           "    return 0;\n";
}

}  // namespace

// ===========================================================================
// ROW 1 — the issue's LITERAL repro, in its plain-local-binding position: the
// chain call's result is bound to a local, and the local's scope-end release
// (§28.9) is what discharges the cell it owns.
//
// RED on the base: 12800 B leaked in 200 allocations (one 64 B cell per
// call). GREEN with the fix.
// ===========================================================================
BEZEL_TEST(chain_call_closure_return_release_9525,
           issue_repro_chain_call_local_binding_is_released_spec_28_9) {
    expectClean(runAotChecked(program(kChainCalleeMember,
                                      loopBody("var f := Mk2()();"))),
                0, "200\n");
}

// ===========================================================================
// ROW 2 — the same chain call, but through a closure-returning METHOD whose
// result is a closure: `Mk()()` where `Mk(): () -> (int) -> int`. The callee
// is a call to a user method, so the chain's callee closure is minted by the
// method's ReturnStmt closure retain (§28.9 / #712) and the chain's result
// is +1 for the caller.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(chain_call_closure_return_release_9525,
           chain_call_on_closure_returning_method_is_released_spec_28_9) {
    expectClean(runAotChecked(program(kChainCalleeMemberAlt,
                                      loopBody("var f := Mk()();"))),
                0, "200\n");
}

// ===========================================================================
// ROW 3 — the chain of chains: `Mk3()()()`. The callee of the outermost call
// is ITSELF a chain call, so the rule must recurse; the middle call's result
// is the outer call's callee temporary, and the outer call's result is the
// cell the caller owns.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(chain_call_closure_return_release_9525,
           chain_of_chain_calls_is_released_spec_28_9) {
    expectClean(runAotChecked(program(kChainOfChainsMember,
                                      loopBody("var f := Mk3()()();"))),
                0, "200\n");
}

// ===========================================================================
// ROW 4 — the chain call WITH ARGUMENTS: `Mk2(3)()`. The callee call takes
// an argument, which changes nothing about the ownership discipline — the
// callee closure is still a +1 producer and the chain's result is still the
// caller's.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(chain_call_closure_return_release_9525,
           chain_call_with_arguments_is_released_spec_28_9) {
    const std::string members =
        "  static method Mk2(k: int): () -> (int) -> int =>\n"
        "    lambda(): (int) -> int => lambda(x: int) => x * k;\n";
    expectClean(runAotChecked(program(members, loopBody("var f := Mk2(3)();"))),
                0, "200\n");
}

// ===========================================================================
// ROW 5 — the chain call inside a LAMBDA's body: the lambda's own frame owns
// the cell, and the lambda's scope end is where the local's release fires.
//
// RED on the base: 12800 B leaked in 200 allocations (the lambda is invoked
// 200 times, once per iteration). GREEN with the fix.
// ===========================================================================
BEZEL_TEST(chain_call_closure_return_release_9525,
           chain_call_in_lambda_body_is_released_spec_28_9) {
    const std::string body =
        "    var t := 0;\n"
        "    var g := lambda(): int => do\n"
        "      var f := Mk2()();\n"
        "      return 7;\n"
        "    end;\n"
        "    for var i in 0 ..< 200 do\n"
        "      t := t + g();\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n";
    expectClean(runAotChecked(program(kChainCalleeMember, body)), 0, "1400\n");
}

// ===========================================================================
// ROW 6 — the chain call DISCARDED: `_ := Mk2()();`. The discard is a
// discharge point (§17.13: the discard "does nothing beyond the warning
// suppression" — that removes the `Dispose()`, not the runtime's own
// release), and §28.3.11 disposes an unbound temporary at the end of the
// full expression in which it is produced.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(chain_call_closure_return_release_9525,
           chain_call_result_discarded_is_released_spec_28_9) {
    expectClean(runAotChecked(program(kChainCalleeMember,
                                      loopBody("_ := Mk2()();"))),
                0, "200\n");
}

// ===========================================================================
// ROW 7 — the chain call as the operand of the §27.7.1 comparison: the
// issue's other literal repro. The comparison only READS its operands, so
// the operand's cell is at its LAST USE there and the comparison expression
// is what discharges it.
//
// `Mk2()() = g` is FALSE (§27.7.1: "A lambda never equals a method
// reference"; and two separately-constructed lambdas are not equal either),
// so the total is 0.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(chain_call_closure_return_release_9525,
           chain_call_operand_of_comparison_is_released_spec_27_7_1) {
    const std::string body =
        "    var t := 0;\n"
        "    var g := lambda(x: int) => x * 7;\n"
        "    for var i in 0 ..< 200 do\n"
        "      if Mk2()() = g then t := t + 1; end if;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n";
    expectClean(runAotChecked(program(kChainCalleeMember, body)), 0, "0\n");
}

// ===========================================================================
// ROW 8 — the BOUNDARY CONTROL: the named-local twin. `var g := Mk2(); var
// f := g();` binds the SAME closure the chain call produces, but through a
// LOCAL, so `isLambdaClosureReturnCall` admits it — and the local's own
// scope-end release discharges the call's result. The chain must not
// discharge it as well: this row is RED under a plausible wrong fix (one
// that releases the chain's result AND leaves the local's own release
// armed), which the runtime's §28.9 over-release check reports.
//
// GREEN on the base and with the fix (it pins the boundary, not the bug).
// ===========================================================================
BEZEL_TEST(chain_call_closure_return_release_9525,
           named_local_twin_is_not_double_released_spec_28_9) {
    expectClean(runAotChecked(program(kChainCalleeMember,
                                      loopBody("var g := Mk2(); var f := g();"))),
                0, "200\n");
}

// ===========================================================================
// ROW 9 — the BOUNDARY CONTROL: the closure-returning METHOD that is NOT a
// chain — `var f := Mk();`. `isUserMethodClosureReturnCall` already
// recognised it (the callee resolves to the method's MethodSymbol and the
// method's DECLARED return type is a function type), so the local owns the
// +1 and discharges it at its scope end. The chain fix must not change this
// shape's behaviour: it is the sibling the chain's own rule is modelled on.
//
// GREEN on the base and with the fix (it pins the boundary, not the bug).
// ===========================================================================
BEZEL_TEST(chain_call_closure_return_release_9525,
           closure_returning_method_result_is_released_spec_28_9) {
    expectClean(runAotChecked(program(kClosureReturningMember,
                                      loopBody("var f := Mk();"))),
                0, "200\n");
}
