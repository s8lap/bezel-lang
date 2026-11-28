// fix #9847 (§9.7 *Records and disposal* / §14.1 / §22.3 *Parameter
// modifiers* / §27.3 *Lambda expressions* / §28.9 *Runtime-managed types*,
// v0.360): three more raw-store shapes of a by-value `string` (or `T` at
// `string`) parameter that the #9771 / #9826 retain left out, each a
// heap-use-after-free on r30-c1 (MEASURED, `bezelc --sanitize=address`, 200
// passes). In every one a record's synthesized positional constructor stores
// the parameter RAW, the record outlives the call, and the caller's release of
// its argument then frees the string the record still names.
//
// C. A construction assigned to an `out` / `ref` PARAMETER (`r := new RS(s,
//    2)` with `out r: RS`). The target is a ParameterSymbol, which the
//    #9826 plain-local arm skipped; the store writes the CALLER's variable
//    (§22.3), so the construction always outlives the call.
// D. A construction assigned to a by-value record PARAMETER, then stored
//    (`r := new RS(s, 2); K.KeepR := r;`). It now follows the #9826 local
//    rule with the parameter as the tracked value: marked unless the
//    parameter is provably call-bounded in the body that declares it.
// E. A generic method returning an EXPRESSION-bodied lambda that builds a
//    record from its `T` parameter (`lambda(v) => new RG<T>(v, 2)`), at
//    `T = string`. The block-bodied lambda reached the #9826 return arm; the
//    expression-bodied one ran no collector.
//
// ORACLE. `runAotCheckedLenient` (generated-code ASan on; LeakSanitizer off)
// pins the use-after-free and the exact output: the retain sits at the sink,
// the leak direction of #9743 / #9771 / #9826 (the #9834 class), so the fixed
// shapes may still leak. The control runs under `runAotChecked`
// (LeakSanitizer ON).

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;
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

void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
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

// `K` is a heap holder that outlives every pass; `statics` declares the
// callee, `body` runs once per pass of a 200-pass loop with `i` the pass, and
// `tail` prints what the holder kept after the loop (a freed string reads as
// an ASan report).
std::string withSink(const std::string& statics, const std::string& body,
                     const std::string& tail) {
    return std::string(
               "module M; import System; "
               "public record RS(s: string, k: int); "
               "public record RW(r: RS, k: int); "
               "public record RG<T>(v: T, k: int); "
               "public class Sink "
               "  public property KeepR: RS := new RS(\"\", 0); "
               "  public property KeepW: RW := new RW(new RS(\"\", 0), 0); "
               "  public property KeepG: RG<string> := new RG<string>(\"\", 0); "
               "  public property KeepGN: RG<string?> := "
               "    new RG<string?>(null, 0); "
               "  public property KeepGR: RG<RS> := "
               "    new RG<RS>(new RS(\"\", 0), 0); "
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

// Row 1 — THE ISSUE'S SHAPE C: a construction assigned to an `out`
// parameter, the caller then storing what it received.
BEZEL_TEST(param_raw_store_retain_9847,
           issue_repro_construction_assigned_to_out_parameter_spec_22_3) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Mk(s: string, out r: RS) "
        "  r := new RS(\"\", 0); r := new RS(s, 2); end Mk; "
        "public static method Put(s: string) "
        "  var r: RS; Mk(s, out r); K.KeepR := r; end Put; ",
        "      Put(\"p\" + i.ToString()); ",
        "Console.WriteLine(K.KeepR.s.Length); "));
    didNotCrash(r, 0, "4\n");
}

// Row 2 — the `ref` spelling of shape C, the construction nested one level
// (`new RW(new RS(s, 2), 1)`) and the caller only READING what it received:
// the caller's release of its argument comes before the read.
BEZEL_TEST(param_raw_store_retain_9847,
           nested_construction_assigned_to_ref_parameter_then_read_spec_22_3) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Mk(s: string, ref w: RW) "
        "  w := new RW(new RS(s, 2), 1); end Mk; ",
        "      var w := new RW(new RS(\"\", 0), 0); "
        "      Mk(\"p\" + i.ToString(), ref w); t := t + w.r.s.Length; ",
        "Console.WriteLine(t); "));
    didNotCrash(r, 0, "690\n");
}

// Row 3 — shape C in a generic method instantiated at `string`, `int` and
// `string?` in one program: the retain is decided per instantiation (the
// `int` one takes none).
BEZEL_TEST(param_raw_store_retain_9847,
           generic_out_parameter_at_string_int_and_nullable_string_spec_14_1) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Mk<T>(v: T, out r: RG<T>) "
        "  r := new RG<T>(v, 2); end Mk; ",
        "      var a: RG<string>; Mk<string>(\"p\" + i.ToString(), out a); "
        "      K.KeepG := a; "
        "      var b: RG<int>; Mk<int>(i, out b); t := t + b.v; "
        "      var c: RG<string?>; Mk<string?>(\"n\" + i.ToString(), out c); "
        "      K.KeepGN := c; ",
        "Console.WriteLine(K.KeepG.v.Length + t + K.KeepGN.v!.Length); "));
    didNotCrash(r, 0, "19908\n");
}

// Row 4 — THE ISSUE'S SHAPE D: a construction assigned to a by-value record
// parameter, the parameter then stored.
BEZEL_TEST(param_raw_store_retain_9847,
           issue_repro_construction_assigned_to_by_value_parameter_spec_9_7) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Put(s: string, r: RS) "
        "  r := new RS(s, 2); K.KeepR := r; end Put; ",
        "      Put(\"p\" + i.ToString(), new RS(\"\", 0)); ",
        "Console.WriteLine(K.KeepR.s.Length); "));
    didNotCrash(r, 0, "4\n");
}

// Row 5 — shape D with the escape the walk must see: the reassigned
// by-value parameter RETURNED from a generic method at `string` and `int`.
BEZEL_TEST(param_raw_store_retain_9847,
           generic_by_value_parameter_reassigned_and_returned_spec_14_1) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Put<T>(v: T, r: RG<T>): RG<T> "
        "  r := new RG<T>(v, 2); return r; end Put; ",
        "      K.KeepG := Put<string>(\"p\" + i.ToString(), "
        "                             new RG<string>(\"\", 0)); "
        "      t := t + Put<int>(i, new RG<int>(0, 0)).v; ",
        "Console.WriteLine(K.KeepG.v.Length + t); "));
    didNotCrash(r, 0, "19904\n");
}

// Row 6 — shape D from inside a LAMBDA: the lambda assigns a construction to
// the ENCLOSING method's captured by-value parameter, which the enclosing
// method then stores. The lambda's own body cannot prove the parameter
// call-bounded (its uses are outside that body), so the construction is
// retained.
BEZEL_TEST(param_raw_store_retain_9847,
           lambda_assigns_captured_by_value_parameter_then_stored_spec_27_3) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Put(s: string, r: RS) "
        "  var f := lambda() => do r := new RS(s, 2); end; "
        "  f(); K.KeepR := r; end Put; ",
        "      Put(\"p\" + i.ToString(), new RS(\"\", 0)); ",
        "Console.WriteLine(K.KeepR.s.Length); "));
    didNotCrash(r, 0, "4\n");
}

// Row 7 — THE ISSUE'S SHAPE E: a generic method returning an
// expression-bodied lambda that builds a record from its `T` parameter, at
// `T = string`, the lambda's result stored.
BEZEL_TEST(param_raw_store_retain_9847,
           issue_repro_generic_method_returned_lambda_at_string_spec_27_3) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Mkf<T>(): (T) -> RG<T> => "
        "  lambda(v) => new RG<T>(v, 2); ",
        "      var f := Mkf<string>(); K.KeepG := f(\"p\" + i.ToString()); ",
        "Console.WriteLine(K.KeepG.v.Length); "));
    didNotCrash(r, 0, "4\n");
}

// Row 8 — shape E at `string`, `int`, `string?`, a record and `Array<string>`
// in one program: only the `string` and `string?` instantiations retain; the
// `int`, record and `Array<string>` ones are unchanged.
BEZEL_TEST(param_raw_store_retain_9847,
           generic_returned_lambda_at_five_instantiations_spec_14_1) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Mkf<T>(): (T) -> RG<T> => "
        "  lambda(v) => new RG<T>(v, 2); ",
        "      var fs := Mkf<string>(); K.KeepG := fs(\"p\" + i.ToString()); "
        "      var fi := Mkf<int>(); t := t + fi(i).v; "
        "      var fn := Mkf<string?>(); K.KeepGN := fn(\"n\" + i.ToString()); "
        "      var fr := Mkf<RS>(); K.KeepGR := fr(new RS(\"r\" + i.ToString(), 1)); "
        "      var fa := Mkf<Array<string>>(); var a := new Array<string>(); "
        "      a.Add(\"a\" + i.ToString()); t := t + fa(a).v[0].Length; ",
        "Console.WriteLine(K.KeepG.v.Length + t + K.KeepGN.v!.Length + "
        "                  K.KeepGR.v.s.Length); "));
    didNotCrash(r, 0, "20602\n");
}

// Control 1 (green on r30-c1) — a construction assigned to a by-value
// parameter that is only READ: the parameter is call-bounded in its own
// body, so nothing is retained and nothing leaks. Red under a fix that marks
// every construction assigned to a parameter rather than one whose parameter
// outlives the call (dropping the bounded walk of shape D).
BEZEL_TEST(param_raw_store_retain_9847,
           control_by_value_parameter_reassigned_only_read_borrows_spec_9_7) {
    auto r = runAotChecked(withSink(
        "public static method Put(s: string, r: RS): int "
        "  r := new RS(s, 2); return r.s.Length + r.k; end Put; ",
        "      t := t + Put(\"p\" + i.ToString(), new RS(\"\", 0)); ",
        "Console.WriteLine(t); "));
    didNotCrash(r, 0, "1090\n");
    assertNoLeak(r);
}
