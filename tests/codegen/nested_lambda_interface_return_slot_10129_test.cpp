// Regression tests for #10129 — a NESTED lambda whose INNERMOST body is a
// value that must be CONVERTED to an interface at the target's INNER return
// slot (`() -> () -> IShape` over a record body) compiled without a
// diagnostic and SEGFAULTED when called.
//
// Spec (v0.361):
//   §27.3 *Admission at a target-typed non-call position*: "A lambda literal
//    at a position that supplies a function-typed target other than a call
//    argument … is admitted under the argument-position rule … the body is
//    typed, and its inferred return type must equal the target's return slot
//    or implicitly convert to it (§5.1)". The NESTED literal is at such a
//    position: it is the ENCLOSING lambda's body, so it stands at the
//    enclosing lambda's return slot — the same slot a literal written
//    directly at that local would stand at.
//   §5.1 *Reference conversions*: "a type to an interface it implements or
//    conforms to: … records and enums by declaration (§9.6), boxing".
//   §8.6: "When a value type is used where `Object` (or an interface
//    implemented by the value type) is expected, the value is **boxed**".
//
// THE DEFECT (MEASURED on this fix's parent, r30-c1 @ 4ff264ff6, with
// `scripts/agent_check.sh --probe --asan`): the issue's literal repro died
// with an AddressSanitizer SEGV in `main` ("SEGV on unknown address
// 0x000000000002 … READ memory access"). The SINGLE-level spelling of the
// same conversion (`var h: () -> IShape := lambda() => sq;`) worked, and the
// nested numeric widening (`() -> () -> long` from `7`) worked.
//
// CAUSE. Codegen marks the literal at a target-typed position with
// `targetSlotLambda_` and reads that marker in `lowerLambda` to take the
// SLOT's representation and to box a value-typed body to it (§8.6). The
// three DIRECT positions set the marker (a typed local's or field's
// initializer, a `return` against a declared function-typed return, an arrow
// body); the NESTED literal is marked by neither — but its expected type IS
// handed down, by `lowerLambda`'s descent into the enclosing lambda's return
// slot. So the nested closure kept the BODY's representation (`%record.Sq`)
// while every caller of the `() -> IShape` value read the slot's (`ptr`) —
// SEGV on the first call through it.
//
// KNOWN, SEPARATE: the §8.6 box a lambda mints for an interface / `Object`
// slot is not released by the CALLER of the function value (24 B per call) —
// the same box-return sink pairing a method's own arrow body has: #9543
// lane C. ROW 1 therefore runs on `runAot` (leaks off) and asserts the
// ASAN LEG (no `ERROR: AddressSanitizer`); ROW 2 binds each result with
// `using var`, so §28.3's disposal releases the box and the row IS
// leak-checked over 200 iterations.
//
// FAIL-WITHOUT / PASS-WITH: every row is RED on the base compiler (a SEGV,
// or the IR verifier's "Function return type does not match operand type of
// return inst!" abort for the ascribed spelling); the verdicts are in the
// commit message.
//
// per §5.1, §8.6, §27.3, §27.1.1 (v0.361)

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

// ---- ROW 1: the issue's literal repro, verbatim ----
//
// `var i: () -> () -> IShape := lambda() => lambda() => sq;` — the nested
// literal's body (`sq`, a `Sq` record) converts to `IShape` at the inner
// slot (§5.1, §8.6), so the closure returns a boxed `IShape` and
// `i()().Area()` is 4; `h().Area()` is 4; the sum printed is 8.
//
// RED on the base: an AddressSanitizer SEGV in `main`.
BEZEL_TEST(nested_lambda_interface_return_slot_10129,
           nested_lambda_record_to_interface_return_spec_27_3_8_6) {
    didNotCrash(runAot(
        "module Conf; "
        "public interface IShape "
        "  method Area(): int; "
        "end IShape; "
        "public record Sq(S: int): IShape "
        "  public method Area(): int => S * S; "
        "end Sq; "
        "public class Program "
        "  public static method Main() "
        "    var sq := new Sq(2); "
        "    var h: () -> IShape := lambda() => sq; "
        "    var i: () -> () -> IShape := lambda() => lambda() => sq; "
        "    Console.WriteLine(h().Area() + i()().Area()); "
        "  end Main; "
        "end Program;"),
        0, "8\n");
}

// ---- ROW 2: 200 iterations, leak-checked ----
//
// The same shape, called 200 times (200 × 8 = 1600). Each result is bound
// with `using var`, so §28.3's disposal releases the §8.6 box the lambda
// mints and the row IS leak-checked: a per-call leak shows under LSan.
//
// RED on the base: an AddressSanitizer SEGV in `main` on the first call.
BEZEL_TEST(nested_lambda_interface_return_slot_10129,
           nested_lambda_record_to_interface_return_loop_200_spec_27_3_8_6) {
    expectClean(runAotChecked(
        "module Conf; "
        "public interface IShape "
        "  method Area(): int; "
        "end IShape; "
        "public record Sq(S: int): IShape "
        "  public method Area(): int => S * S; "
        "end Sq; "
        "public class Program "
        "  public static method Main() "
        "    var sq := new Sq(2); "
        "    var h: () -> IShape := lambda() => sq; "
        "    var i: () -> () -> IShape := lambda() => lambda() => sq; "
        "    var total := 0; "
        "    var k := 0; "
        "    while k < 200 do "
        "      using var a: IShape := h(); "
        "      using var b: IShape := i()(); "
        "      total := total + a.Area() + b.Area(); "
        "      k := k + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program;"),
        0, "1600\n");
}

// ---- ROW 3: the ASCRIBED inner return type ----
//
// §27.3: "An ascribed lambda's `return` operands and expression body are
// declared-result positions" — the ascription `IShape` is the nested
// literal's written return type, and the record body converts to it under
// §5.1 (boxing, §8.6) exactly as the un-ascribed body does.
//
// RED on the base: the compiler ABORTED (IR verifier: "Function return type
// does not match operand type of return inst! — ret %record.Sq" into the
// `ptr`-returning closure).
BEZEL_TEST(nested_lambda_interface_return_slot_10129,
           nested_lambda_ascribed_interface_return_spec_27_3_8_6) {
    didNotCrash(runAot(
        "module Conf; "
        "public interface IShape "
        "  method Area(): int; "
        "end IShape; "
        "public record Sq(S: int): IShape "
        "  public method Area(): int => S * S; "
        "end Sq; "
        "public class Program "
        "  public static method Main() "
        "    var sq := new Sq(2); "
        "    var i: () -> () -> IShape := lambda() => lambda(): IShape => sq; "
        "    Console.WriteLine(i()().Area()); "
        "  end Main; "
        "end Program;"),
        0, "4\n");
}

// ---- ROW 4: three levels of nesting ----
//
// The descent reaches the innermost slot at any depth: the innermost literal
// stands at the middle literal's return slot, which stands at the outer
// literal's.
//
// RED on the base: an AddressSanitizer SEGV in `main`.
BEZEL_TEST(nested_lambda_interface_return_slot_10129,
           three_level_nested_lambda_record_to_interface_spec_27_3_8_6) {
    didNotCrash(runAot(
        "module Conf; "
        "public interface IShape "
        "  method Area(): int; "
        "end IShape; "
        "public record Sq(S: int): IShape "
        "  public method Area(): int => S * S; "
        "end Sq; "
        "public class Program "
        "  public static method Main() "
        "    var sq := new Sq(2); "
        "    var i: () -> () -> () -> IShape := "
        "      lambda() => lambda() => lambda() => sq; "
        "    Console.WriteLine(i()()().Area()); "
        "  end Main; "
        "end Program;"),
        0, "4\n");
}
