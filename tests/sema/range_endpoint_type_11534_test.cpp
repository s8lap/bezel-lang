// fix #11534 (§16.1, §16.3, v0.377): EVERY written endpoint of a range
// literal is a `T` value, and `T` is one of the integer types or `char`.
//
// §16.1: "The literal is read as a `Range<T>` when every written endpoint
// converts to `T` under §5.1 ... and each endpoint is then a `T`."
// §16.3: "`T` is restricted by the compiler to the integer types (`byte`,
// `sbyte`, `short`, `ushort`, `int`, `uint`, `long`, `ulong`) and `char`.
// Other substitutions are rejected — at the range expression or the
// `Range<T>` annotation".
//
// The type check read only the endpoint that SUPPLIES the element type (the
// low one, or the high one when the low is absent). The other written
// endpoint was never read, so:
//
//   * `1..s` over a `string` and `1..d` over a `double` reached codegen and
//     emitted an `icmp` over a pointer / a double — the LLVM verifier
//     aborted the compile ("Both operands to ICmp instruction are not of the
//     same type!");
//   * `1..b` over a `bool` COMPILED AND RAN (the program printed 0), and
//     `1..e` over an enum compiled and ran too.
//
// The fix reads the other endpoint at the range expression and refuses it
// with the §16.1 / §16.3 diagnostic.
//
// The rows below pin the refusal in the positions the issue names — a `for`
// source, a slice index, a value, an `in` (contains test) operand — and the
// OVERLOAD-RESOLUTION consequence: §22.6 gives a lambda-literal argument the
// CANDIDATE's parameter types and types its body under that row, so a body
// whose range endpoint is a `string` does not type under the `(string) ->
// int` candidate — that candidate is inapplicable and the `(int) -> int`
// candidate is selected instead of the call being ambiguous.
//
// ORACLE: runAot. The reject rows assert the specific diagnostic AND that
// the back end never ran (the base aborted in the LLVM verifier, or ran the
// program); the accept row asserts the program's OUTPUT.
//
// The rows that a VALID range must still be admitted by (a `char` range, a
// `long` range, a range pattern, a slice, a `Contains` call) are conformance
// corpus cases, not rows here: a row that is green on the base pins nothing.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;

namespace {

// The §16.1 / §16.3 diagnostic the range expression now carries for the
// endpoint that is not the element type's source.
const char* kSec161 = "\xC2\xA7""16.1";
const char* kSec163 = "\xC2\xA7""16.3";

// The refusal, at the range expression: the endpoint's type, and the rule.
std::string endpointMessage(const char* typeName) {
    return std::string("the high endpoint of the range has type `") +
           typeName + "`, but a range literal's endpoint is a `T` value";
}

// The shared expectation of the reject rows: the program is refused AT COMPILE
// TIME, with the §16.1 / §16.3 diagnostic for the endpoint's type.
//
// The two negative assertions are the point of the row: on the base the
// program reached the back end (the LLVM verifier aborted the compile) or
// RAN, so the diagnostic the row asserts was absent.
void expectEndpointRefused(const JitResult& r, const char* typeName) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(r, endpointMessage(typeName).c_str()));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSec161));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kSec163));
    // The base's back-end abort is gone: the program is refused by the type
    // check, not by the verifier.
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
}

}  // namespace

// §16.1 / §16.3: a `string` high endpoint in a `for` source. On the base
// the program reached codegen and the LLVM verifier aborted the compile.
BEZEL_TEST(range_endpoint_type_11534,
           for_source_string_high_endpoint_rejected_spec_16_3) {
    auto r = runAot(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var s := \"abc\"; "
        "    var t := 0; "
        "    for var j in 1..s do t := t + 1; end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    expectEndpointRefused(r, "string");
}

// §16.1 / §16.3: a `bool` high endpoint. On the base this program COMPILED
// AND RAN (it printed 0) — a silently wrong program, which the ruling of the
// run forbids.
BEZEL_TEST(range_endpoint_type_11534,
           for_source_bool_high_endpoint_rejected_spec_16_3) {
    auto r = runAot(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var b := true; "
        "    var t := 0; "
        "    for var j in 1..b do t := t + 1; end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    expectEndpointRefused(r, "bool");
}

// §16.1 / §16.3: a `double` high endpoint. On the base the program reached
// codegen and the LLVM verifier aborted the compile.
BEZEL_TEST(range_endpoint_type_11534,
           for_source_double_high_endpoint_rejected_spec_16_3) {
    auto r = runAot(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var d := 2.5; "
        "    var t := 0; "
        "    for var j in 1..d do t := t + 1; end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    expectEndpointRefused(r, "double");
}

// §16.1 / §16.3: an ENUM high endpoint. §10.5: "An enum, though each of its
// values is backed by an integer, is not a primitive" — so an enum is not
// one of §16.3's admitted `T`s. On the base this program compiled and ran.
BEZEL_TEST(range_endpoint_type_11534,
           for_source_enum_high_endpoint_rejected_spec_16_3) {
    auto r = runAot(
        "module M; import System; "
        "public enum Color Red, Green; end Color; "
        "public class Program "
        "  public static method Main(): int "
        "    var e := Color.Red; "
        "    var t := 0; "
        "    for var j in 1..e do t := t + 1; end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    expectEndpointRefused(r, "Color");
}

// §16.1 / §16.3: the VALUE position — `var r := 1..s;`. On the base the
// program reached codegen and the LLVM verifier aborted the compile.
BEZEL_TEST(range_endpoint_type_11534,
           value_position_string_high_endpoint_rejected_spec_16_3) {
    auto r = runAot(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var s := \"x\"; "
        "    var r := 1..s; "
        "    Console.WriteLine(r.IsEmpty); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    expectEndpointRefused(r, "string");
}

// §16.1 / §16.3: the SLICE position — `arr[1..s]`. On the base the program
// reached codegen and the LLVM verifier aborted the compile.
BEZEL_TEST(range_endpoint_type_11534,
           slice_index_string_high_endpoint_rejected_spec_16_3) {
    auto r = runAot(
        "module M; import System; import System.Collections.Generic; "
        "public class Program "
        "  public static method Main(): int "
        "    var arr: Array<int> := [1, 2, 3, 4, 5]; "
        "    var s := \"x\"; "
        "    var r := arr[1..s]; "
        "    Console.WriteLine(r.Count); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    expectEndpointRefused(r, "string");
}

// §16.1 / §16.3: the CONTAINS-TEST position — `5 in 1..s` (§17.5). On the
// base the program reached codegen and the LLVM verifier aborted the
// compile.
BEZEL_TEST(range_endpoint_type_11534,
           contains_test_string_high_endpoint_rejected_spec_16_3) {
    auto r = runAot(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var s := \"x\"; "
        "    if 5 in 1..s then Console.WriteLine(1); else Console.WriteLine(0); end if; "
        "    return 0; "
        "  end Main; "
        "end Program;");
    expectEndpointRefused(r, "string");
}

// §22.6 + §16.1 / §16.3: the OVERLOAD-RESOLUTION consequence. A
// lambda-literal argument takes the CANDIDATE's parameter types (§27.4) and
// its body is typed under that row (§22.6 *Lambda-literal arguments*), so a
// body whose range endpoint is the `string` parameter does not type under the
// `(string) -> int` candidate: that candidate is inapplicable and the
// `(int) -> int` candidate is selected. On the base the body typed under
// both rows (the range endpoint was never checked), so the call was refused
// as ambiguous.
BEZEL_TEST(range_endpoint_type_11534,
           lambda_overload_selects_the_integer_candidate_spec_22_6) {
    auto r = runAot(
        "module M; import System; "
        "public class Program "
        "  public static method Apply(f: (int) -> int): int => f(1); "
        "  public static method Apply(f: (string) -> int): int => 2; "
        "  public static method Main(): int "
        "    Console.WriteLine(Apply(lambda(x) => do "
        "      var t := 0; "
        "      for var j in 1..x do t := t + 1; end for; "
        "      return t; "
        "    end)); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n");
}
