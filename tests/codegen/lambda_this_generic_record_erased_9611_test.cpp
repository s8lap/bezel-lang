// Regression tests for #9611 — a closure whose body IS the receiver, formed
// in a GENERIC record's method, aborted the compiler with an LLVM verifier
// error ("Function return type does not match operand type of return inst!
// ret ptr %2") in the ERASED TEMPLATE's closure body. The generic residual of
// #9560 (the non-generic shape).
//
// Spec (v0.360):
//   §14.1 *Generics*: a generic record's method body is emitted as an erased
//    template and once per specialization; both must be well-formed.
//   §9.4 *The receiver value is fixed at the call*: "For the whole activation
//    `this` denotes that value — its own bytes … A closure formed in the body
//    — a lambda that names `this` … — captures the fixed receiver value by
//    copy".
//   §27.3 *Expression body*: the body expression's type is the return type.
//
// THE DEFECT (MEASURED on r30-c1 @ 30f584a7b): the erased template's closure
// was declared to return the record STRUCT (`%record.Box`), but its body
// returned the receiver cell's POINTER (`ret ptr %2`): `thisReceiverOwner`
// declines the by-value load of a lambda body whose generic owner has no live
// substitution (#8127), and the erased template is exactly that.
//
// THE FIX. `Emitter::coerceThisRecordValue` (LlvmBackend_Layout.cpp): a lambda
// body inside a generic record's / choice's erased template loads the
// receiver's struct when (and only when) the destination type IS the
// unsubstituted record struct — the same by-value convention the
// specialization uses.
//
// per §14.1, §9.4, §27.3 (v0.360)

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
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

void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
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

// ---- ROW 1: the issue's repro, stdout-asserted ----
//
// RED on the base: the compiler aborted (`ret ptr %2`), nothing ran.
BEZEL_TEST(lambda_this_generic_record_erased_9611,
           generic_record_closure_returns_receiver_spec_14_1_9_4_27_3) {
    didNotCrash(runAot(
        "module M; "
        "public record Box<T>(V: T) "
        "  public method Self(): () -> Box<T> => lambda() => this; "
        "end Box; "
        "public class Program "
        "  public static method Main() "
        "    var b := new Box<int>(5); "
        "    var g := b.Self(); "
        "    Console.WriteLine(g().V); "
        "  end Main; "
        "end Program;"),
        0, "5\n");
}

// ---- ROW 2: a two-parameter generic record, two instantiations ----
//
// The erased template is shared; each specialization returns its own value.
//
// RED on the base: the same verifier abort.
BEZEL_TEST(lambda_this_generic_record_erased_9611,
           generic_record_two_params_two_instantiations_spec_14_1_9_4_27_3) {
    didNotCrash(runAot(
        "module M; "
        "public record Pair<A, B>(X: A, Y: B) "
        "  public method Self(): () -> Pair<A, B> => lambda() => this; "
        "end Pair; "
        "public class Program "
        "  public static method Main() "
        "    var p := new Pair<int, string>(3, \"s\"); "
        "    var q := new Pair<string, int>(\"t\", 4); "
        "    var gp := p.Self(); "
        "    var gq := q.Self(); "
        "    Console.WriteLine(gp().X); "
        "    Console.WriteLine(gp().Y); "
        "    Console.WriteLine(gq().X); "
        "    Console.WriteLine(gq().Y); "
        "  end Main; "
        "end Program;"),
        0, "3\ns\nt\n4\n");
}

// ---- ROW 3: the 200-iteration loop, leak-checked ----
//
// One closure and one capture cell per iteration; a per-capture leak cannot
// hide under the sanitizer's noise. The payload is an `int` (no
// runtime-managed reference), so the row is not entangled with #9612 (a
// value-shaped receiver capture of a STRING payload leaks, a separate open
// defect this commit does not claim). 200 x 1000 + (0 + ... + 199) = 219900.
//
// RED on the base: the compiler aborted, so nothing ran.
BEZEL_TEST(lambda_this_generic_record_erased_9611,
           generic_record_closure_returns_receiver_loop_200_spec_14_1_9_4_27_3) {
    expectClean(runAotChecked(
        "module M; "
        "public record Box<T>(V: T) "
        "  public method Self(): () -> Box<T> => lambda() => this; "
        "end Box; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 do "
        "      var b := new Box<int>(i + 1000); "
        "      var g := b.Self(); "
        "      total := total + g().V; "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;"),
        0, "219900\n");
}
