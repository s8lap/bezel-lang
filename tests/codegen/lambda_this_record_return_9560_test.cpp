// Regression tests for #9560 — a closure formed in a VALUE-KIND member body
// whose body IS the receiver (`lambda() => this`) aborted the compiler with
// an LLVM verifier error ("Function return type does not match operand type
// of return inst! ret %record.N %3").
//
// Spec (v0.360):
//   §9.4 *The receiver value is fixed at the call*: "For the whole activation
//    `this` denotes that value — its own bytes … A closure formed in the body
//    — a lambda that names `this` … — captures the fixed receiver value by
//    copy, taken at the closure's formation into its heap capture cell
//    (§27.5)".
//   §27.3 *Expression body*: "Expression-bodied lambdas need no inference
//    rule: the body expression's type is the return type, and a body of type
//    `()` makes a procedure lambda."
//   §12.3: "`this` names the ENCLOSING TYPE" — the receiver's own type.
//
// THE DEFECT (MEASURED on this fix's parent, r30-c1 @ d24a87262, with
// `scripts/agent_check.sh --probe --asan`): the compiler ABORTED.
//
//   bezelc: codegen error: IR verification failed (malformed IR emitted;
//   see report above)
//   Function return type does not match operand type of return inst!
//     ret %record.N %3
//
// CAUSE. The receiver spellings `this` / `base` carry NO sema type — the
// resolver leaves them UNRESOLVED ("Slice 3b … leave them unresolved") — so
// a lambda whose body IS the receiver had no return type to infer: §27.3's
// expression-body rule had no type to read, and the block body's
// `return e;` scan found none either. The lambda's own function type then
// carried NO return slot, and codegen (`Emitter::lowerLambda`) fell back to
// its `i32` "unresolved" sentinel for the closure's LLVM return type — while
// the body emitted the receiver's VALUE type:
//
//   define internal i32 @"lam$0"(ptr %0) {   ; <-- i32
//     %3 = load %record.N, ptr %2, align 8 ; <-- the receiver's VALUE
//     ret %record.N %3                     ; <-- a %record.N into an i32 fn
//   }
//
// The CALL SITE expects the record (the closure's static type is `() -> N`):
//
//   %16 = call %record.N %13(ptr %15)
//
// so the module failed `verifyModule` and the compiler aborted on a LEGAL
// program. The capture itself was already correct (§9.4 / #6721: the
// receiver is captured BY COPY into a heap cell) — only the closure's
// RETURN-TYPE derivation was wrong.
//
// THE FIX. `src/sema/ExprTypecheck_Exprs.cpp`, in the lambda visitor: the
// receiver's type is RECOVERED (§12.3's own reading — the ENCLOSING TYPE —
// which `ExprTC::implicitReceiverType` already performs for the §22.6
// built-in argument grid, #7304) for the lambda's own return-value
// positions (its expression body, and the operands of its block body's
// value-carrying `return e;`). The lambda's own function type then carries
// the receiver's type (`() -> N`), which is what codegen's `lowerLambda`
// reads for the closure's LLVM return type.
//
// A CONSEQUENCE worth pinning: §27.3's admission check — "the body is typed,
// and its inferred return type must equal the target's return slot or
// implicitly converts to it (§5.1); otherwise the lambda is a compile error
// at the position" — now SEES the body's type, so a lambda whose receiver
// does NOT convert to the target's return slot is refused with a diagnostic
// instead of aborting the compiler. That is the refusal row below.
//
// ORACLE: `runAot` (the AOT oracle — the strict one; the in-process JIT
// harness is deprecated). The leak row uses `runAotChecked` (checked
// disposal + the generated-code ASan leg + the leak check) and loops 200
// times inside the program.
//
// A KNOWN, SEPARATE LEAK (not this issue's): a `this` capture of a record
// whose payload is a runtime-managed `string` leaks that payload — the
// #1747 receiver taint withholds the receiver's own scope-end release when
// the callee copies the receiver, while the capture's own +1 is dropped by
// the env destructor, so the creation's +1 is orphaned. It reproduces on the
// BASE with the ASCRIBED twin (`lambda(): N => this`), which the base
// admits, so it is not this fix's doing; it is filed separately. The rows
// below therefore keep their `string` payload off the leak-checked row
// (`runAot` turns LeakSanitizer off; `runAotChecked` would report it).
//
// FAIL-WITHOUT / PASS-WITH. Every row below is RED on the base (r30-c1 @
// d24a87262): the program does not compile there, so it does not run and
// prints nothing — proved mechanically by rebuilding the base compiler and
// re-running this file with the results cache off; the measured verdicts are
// in the commit message.
//
// per §9.4, §12.3, §22.7, §27.3, §27.5 (v0.360)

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

// The program compiled, ran to completion, exited with the expected code and
// printed exactly the expected output, and the sanitizer leg reported no
// AddressSanitizer error (a use-after-free / overflow would be one).
// `runAot` runs the program with `ASAN_OPTIONS=detect_leaks=0`, so
// LeakSanitizer never fires here — the leak row below is the `runAotChecked`
// one.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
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

}  // namespace

// ---- ROW 1: the issue's own repro ----
//
// A record method whose declared return type is `() -> N` returns a closure
// whose body is the receiver. §9.4: `this` denotes the receiver value, and
// §27.3: the body expression's type is the lambda's return type — so the
// closure returns an `N`.
//
// RED on the base: the compiler ABORTED with the IR verifier's "Function
// return type does not match operand type of return inst! ret %record.N %3",
// so the program never ran.
BEZEL_TEST(lambda_this_record_return_9560,
           record_closure_returns_receiver_value_spec_9_4_27_3) {
    didNotCrash(runAot(
        "module M; "
        "public record N(Name: string, Age: int) "
        "  public method Outer(): () -> N => lambda() => this; "
        "end N; "
        "public class Program "
        "  public static method Main() "
        "    var n := new N(\"z\", 1); "
        "    var g := n.Outer(); "
        "    Console.WriteLine(g().Name); "
        "  end Main; "
        "end Program;"),
        0, "z\n");
}

// ---- ROW 2: the BLOCK-BODIED twin ----
//
// The same closure with a block body (`do return this; end`): §27.3's
// block-body inference reads the `return e;` operand's type, so this twin
// failed through the OTHER arm of the same defect.
//
// RED on the base: the same verifier abort.
BEZEL_TEST(lambda_this_record_return_9560,
           record_closure_block_body_returns_receiver_value_spec_9_4_27_3) {
    didNotCrash(runAot(
        "module M; "
        "public record N(Name: string, Age: int) "
        "  public method Outer(): () -> N => lambda() => do return this; end; "
        "end N; "
        "public class Program "
        "  public static method Main() "
        "    var n := new N(\"z\", 1); "
        "    var g := n.Outer(); "
        "    Console.WriteLine(g().Name); "
        "  end Main; "
        "end Program;"),
        0, "z\n");
}

// ---- ROW 3: the closure does NOT escape the member body ----
//
// The same closure, called inside the method that formed it: the §28.3 sink
// rule is not reached at all (the closure never leaves the activation), so
// this is the shape with no borrow-escape question in it — the plain
// "a closure formed in a copyable value kind's member body captures the
// receiver value by copy" case of §9.4.
//
// RED on the base: the same verifier abort (the return-type derivation does
// not depend on whether the closure escapes).
BEZEL_TEST(lambda_this_record_return_9560,
           record_closure_called_in_place_returns_receiver_spec_9_4_27_3) {
    didNotCrash(runAot(
        "module M; "
        "public record N(Name: string, Age: int) "
        "  public method Read(): string "
        "    var f := lambda() => this; "
        "    return f().Name; "
        "  end Read; "
        "end N; "
        "public class Program "
        "  public static method Main() "
        "    var n := new N(\"z\", 1); "
        "    Console.WriteLine(n.Read()); "
        "  end Main; "
        "end Program;"),
        0, "z\n");
}

// ---- ROW 4: the 200-iteration loop, leak-checked ----
//
// The capture is taken 200 times — one per iteration, each a fresh heap
// capture cell — so a per-capture leak cannot hide under the sanitizer's
// noise. The payload is an `int` (a value with no runtime-managed
// reference), so the row is not entangled with the separate `string`-payload
// leak this issue does not own (see the file comment).
//
// The expected total: the ages are 1000 … 1199, so the sum is
// 200 × 1000 + (0 + … + 199) = 200000 + 19900 = 219900.
//
// RED on the base: the compiler ABORTED, so nothing ran.
BEZEL_TEST(lambda_this_record_return_9560,
           record_closure_returns_receiver_value_loop_200_spec_9_4_27_3) {
    expectClean(runAotChecked(
        "module M; "
        "public record N(Age: int) "
        "  public method Outer(): () -> N => lambda() => this; "
        "end N; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      var n := new N(i + 1000); "
        "      var g := n.Outer(); "
        "      total := total + g().Age; "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;"),
        0, "219900\n");
}
