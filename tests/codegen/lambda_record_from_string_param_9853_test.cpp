// fix #9853 (§9.7 *Records and disposal* / §27.3 *Lambda expressions* / §27.5
// / §28.9 *Runtime-managed types*, v0.360): a LAMBDA that returns a record
// built from a `string` it is handed. The lambda twins of the #9771 / #9826 /
// #9847 raw-store class. The record's synthesized positional constructor
// stores the `string` RAW; the record outlives the call (the caller stores
// it); the caller's release of its own argument (or of the capture cell that
// held the string) then frees the string the record still names. MEASURED a
// heap-use-after-free on r30-c1 (`bezelc --sanitize=address`, 200 passes).
//
// A METHOD that returns such a record is covered caller-side (the #4254
// return convention); a closure call has no such caller-side handling, so the
// lambda's own return retains.
//
//   P. the lambda's own `string` parameter:        lambda(s) => new RS(s, 2)
//   C. a captured by-value `string` method param: lambda() => new RS(s, 2)
//
// ORACLE. `runAotCheckedLenient` (generated-code ASan on; LeakSanitizer off)
// pins the use-after-free and the exact output: the retain sits at the
// construction, the leak direction of #9743 / #9771 / #9826 / #9847 (the
// #9834 class), so a fixed shape may still leak.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotCheckedLenient;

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
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// `K` is a heap holder that outlives every pass; `statics` declares the
// lambda factory, `body` runs once per pass of a 200-pass loop with `i` the
// pass, and `tail` prints what the holder kept after the loop (a freed string
// reads as an ASan report).
std::string withSink(const std::string& statics, const std::string& body,
                     const std::string& tail) {
    return std::string(
               "module M; import System; "
               "public record RS(s: string, k: int); "
               "public record RN(s: string?, k: int); "
               "public record RW(r: RS, k: int); "
               "public class Sink "
               "  public property KeepR: RS := new RS(\"\", 0); "
               "  public property KeepN: RN := new RN(null, 0); "
               "  public property KeepW: RW := new RW(new RS(\"\", 0), 0); "
               "end Sink; "
               "public class Program "
               "  public static readonly K: Sink := new Sink(); ") +
           statics +
           "  public static method Main() "
           "    var i := 0; var t := 0; "
           "    while i < 200 do " + body +
           "      i := i + 1; "
           "    end; " + tail +
           "  end Main; "
           "end Program;";
}

}  // namespace

// Row 1 — THE ISSUE'S SHAPE P (q04): an expression-bodied lambda builds a
// record from its own `string` parameter, the caller storing the result.
BEZEL_TEST(lambda_record_from_string_param_9853,
           issue_repro_expression_lambda_string_parameter_spec_27_3) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Mkf(): (string) -> RS => lambda(s) => new RS(s, 2); ",
        "      var f := Mkf(); K.KeepR := f(\"p\" + i.ToString()); ",
        "Console.WriteLine(K.KeepR.s.Length); "));
    didNotCrash(r, 0, "4\n");
}

// Row 2 — THE ISSUE'S SHAPE C (q03): the lambda captures the enclosing
// method's by-value `string` parameter; the capture cell's string is freed
// when the closure is released, while the stored record still names it.
BEZEL_TEST(lambda_record_from_string_param_9853,
           issue_repro_expression_lambda_captured_method_parameter_spec_27_5) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Mkf(s: string): () -> RS => lambda() => new RS(s, 2); ",
        "      var f := Mkf(\"p\" + i.ToString()); K.KeepR := f(); ",
        "Console.WriteLine(K.KeepR.s.Length); "));
    didNotCrash(r, 0, "4\n");
}

// Row 3 — the block-bodied spelling of shape P.
BEZEL_TEST(lambda_record_from_string_param_9853,
           block_lambda_string_parameter_returned_spec_27_3) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Mkf(): (string) -> RS => "
        "  lambda(s) => do return new RS(s, 2); end; ",
        "      var f := Mkf(); K.KeepR := f(\"p\" + i.ToString()); ",
        "Console.WriteLine(K.KeepR.s.Length); "));
    didNotCrash(r, 0, "4\n");
}

// Row 4 — the block-bodied spelling of shape C.
BEZEL_TEST(lambda_record_from_string_param_9853,
           block_lambda_captured_method_parameter_returned_spec_27_5) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Mkf(s: string): () -> RS => "
        "  lambda() => do return new RS(s, 2); end; ",
        "      var f := Mkf(\"p\" + i.ToString()); K.KeepR := f(); ",
        "Console.WriteLine(K.KeepR.s.Length); "));
    didNotCrash(r, 0, "4\n");
}

// Row 5 — a `string?` parameter into a `string?` field.
BEZEL_TEST(lambda_record_from_string_param_9853,
           nullable_string_parameter_and_capture_spec_28_9) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Mkf(): (string?) -> RN => lambda(s) => new RN(s, 2); "
        "public static method Mkc(s: string?): () -> RN => lambda() => new RN(s, 3); ",
        "      var f := Mkf(); K.KeepN := f(\"p\" + i.ToString()); "
        "      if i = 100 then K.KeepN := f(null); end; "
        "      var g := Mkc(\"q\" + i.ToString()); K.KeepR := new RS(g().s!, 1); ",
        "Console.WriteLine(K.KeepN.s!.Length + K.KeepR.s.Length); "));
    didNotCrash(r, 0, "8\n");
}

// Row 6 — a record nested in the constructed record
// (`new RW(new RS(s, 2), 1)`), from both a parameter and a capture.
BEZEL_TEST(lambda_record_from_string_param_9853,
           nested_construction_parameter_and_capture_spec_9_7) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Mkf(): (string) -> RW => "
        "  lambda(s) => new RW(new RS(s, 2), 1); "
        "public static method Mkc(s: string): () -> RW => "
        "  lambda() => new RW(new RS(s, 2), 1); ",
        "      var f := Mkf(); K.KeepW := f(\"p\" + i.ToString()); "
        "      var g := Mkc(\"q\" + i.ToString()); "
        "      K.KeepR := g().r; ",
        "Console.WriteLine(K.KeepW.r.s.Length + K.KeepR.s.Length); "));
    didNotCrash(r, 0, "8\n");
}

// Row 7 — the returned record only READ in place (`f(arg).s.Length`): the
// caller's release of the temporary argument comes before the read of the
// field the record still names.
BEZEL_TEST(lambda_record_from_string_param_9853,
           returned_record_read_in_place_from_temporary_argument_spec_28_9) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Mkf(): (string) -> RS => lambda(s) => new RS(s, 2); ",
        "      var f := Mkf(); t := t + f(\"p\" + i.ToString()).s.Length; ",
        "Console.WriteLine(t); "));
    didNotCrash(r, 0, "690\n");
}

// Row 8 — the returned record read in place and ALSO stored, the closure
// released before the read (a closure-typed local reassigned each pass).
BEZEL_TEST(lambda_record_from_string_param_9853,
           returned_record_read_after_closure_released_spec_28_9) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Mkc(s: string): () -> RS => lambda() => new RS(s, 2); ",
        "      var r: RS; "
        "      do var g := Mkc(\"p\" + i.ToString()); r := g(); end; "
        "      t := t + r.s.Length; K.KeepR := r; ",
        "Console.WriteLine(K.KeepR.s.Length + t); "));
    didNotCrash(r, 0, "694\n");
}
