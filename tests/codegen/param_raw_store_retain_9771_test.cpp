// fix #9771 (§9.7 *Records and disposal* / §28.9 *Runtime-managed types* /
// §35.3 *Construction and payload ownership*, v0.360): a callee that stores
// its by-value `string` PARAMETER into a record construction left the stored
// value naming the caller's string, which the caller then
// released (heap-use-after-free).
//
// THE DEFECT (MEASURED on r30-c1, 200 iterations, `bezelc --sanitize=address`:
// every UAF row below aborts with "heap-use-after-free"). A by-value `string`
// parameter is an unowned borrow of the caller's ONE reference (§28.1; the
// caller releases a fresh temporary after the call, or a record local's field
// at scope end). The string-field store, the return and a closure capture
// each take the callee's own reference. A record construction does not: the
// synthesized positional constructor stores the argument with a bare store,
// and §9.7 says "Reference-typed fields in records are
// always borrows". So `K.KeepR := new RS(s, 2)` kept a pointer the caller
// freed right after `Put(...)` returned.
//
// THE FIX. The callee retains the parameter at each raw-store construction
// whose value escapes (a store into a non-local, a local that is kept or
// handed on, an argument to a user call that may keep it); the stored copy
// then owns its own reference (the #6170 choice-payload model). A local-only
// record, or a temporary read inside its statement, still only borrows.
//
// A §35.3 choice case construction is deliberately left to the #6170
// value-like choice owner machinery (a second retain leaks there).
//
// ORACLE. `runAotCheckedLenient` (generated-code ASan on; LeakSanitizer off)
// pins the use-after-free and the exact output. Overwriting a record
// property never releases the old record's strings (the pre-existing
// record-property-store leak family), so the UAF rows do not pin leaks; the
// controls run under `runAotChecked` (LeakSanitizer ON) and pin that a
// local-only record built from a parameter stays leak-free.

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
               "public choice Shape Circle(r: int), Named(n: string); end Shape; "
               "public record RS(s: string, k: int); "
               "public record RN(ns: string?, k: int); "
               "public record RW(r: RS, k: int); "
               "public record RG<T>(v: T, k: int); "
               "public class Sink "
               "  public property KeepR: RS := new RS(\"\", 0); "
               "  public property KeepN: RN := new RN(\"\", 0); "
               "  public property KeepW: RW := new RW(new RS(\"\", 0), 0); "
               "  public property KeepG: RG<string> := new RG<string>(\"\", 0); "
               "  public property KeepS: Shape := Shape.Circle(0); "
               "end Sink; "
               "public class Program "
               "  public static readonly K: Sink := new Sink(); ") +
           statics +
           "  public static method Main() "
           "    var i := 0; "
           "    while i < 200 do " + body +
           "      i := i + 1; "
           "    end; " + tail +
           "  end Main; "
           "end Program;";
}

}  // namespace

// Row 1 — THE ISSUE'S REPRO, shape 1: a fresh temporary argument.
BEZEL_TEST(param_raw_store_retain_9771,
           issue_repro_fresh_temporary_arg_stored_in_record_spec_9_7) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Put(s: string) K.KeepR := new RS(s, 2); end Put; ",
        "      Put(\"p\" + i.ToString()); ",
        "Console.WriteLine(K.KeepR.s.Length); "));
    didNotCrash(r, 0, "4\n");
}

// Row 2 — THE ISSUE'S REPRO, shape 2: a record-local component argument.
BEZEL_TEST(param_raw_store_retain_9771,
           issue_repro_record_local_component_arg_stored_in_record_spec_28_9) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Put(s: string) K.KeepR := new RS(s, 2); end Put; ",
        "      var w := new RS(\"p\" + i.ToString(), 1); Put(w.s); ",
        "Console.WriteLine(K.KeepR.s.Length); "));
    didNotCrash(r, 0, "4\n");
}

// Row 3 — the construction NESTED one level (`new RW(new RS(s, 2), 1)`).
BEZEL_TEST(param_raw_store_retain_9771,
           nested_construction_stores_param_spec_9_7) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Put(s: string) "
        "  K.KeepW := new RW(new RS(s, 2), 1); end Put; ",
        "      Put(\"p\" + i.ToString()); ",
        "Console.WriteLine(K.KeepW.r.s.Length); "));
    didNotCrash(r, 0, "4\n");
}

// Row 4 — a `string?` parameter into a `string?` field.
BEZEL_TEST(param_raw_store_retain_9771,
           nullable_string_param_stored_in_record_spec_9_7) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Put(s: string?) K.KeepN := new RN(s, 2); end Put; ",
        "      Put(\"p\" + i.ToString()); ",
        "Console.WriteLine(K.KeepN.ns!.Length); "));
    didNotCrash(r, 0, "4\n");
}

// Row 5 — a generic record bound to `string` (`new RG<string>(s, 2)`).
BEZEL_TEST(param_raw_store_retain_9771,
           generic_record_bound_to_string_stores_param_spec_9_7) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Put(s: string) "
        "  K.KeepG := new RG<string>(s, 2); end Put; ",
        "      Put(\"p\" + i.ToString()); ",
        "Console.WriteLine(K.KeepG.v.Length); "));
    didNotCrash(r, 0, "4\n");
}

// Row 6 — the record is built into a LOCAL that is then stored.
BEZEL_TEST(param_raw_store_retain_9771,
           record_local_built_from_param_then_stored_spec_9_7) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Put(s: string) "
        "  var r := new RS(s, 2); K.KeepR := r; end Put; ",
        "      Put(\"p\" + i.ToString()); ",
        "Console.WriteLine(K.KeepR.s.Length); "));
    didNotCrash(r, 0, "4\n");
}

// Row 7 — the record is handed ON to a user callee that keeps it.
BEZEL_TEST(param_raw_store_retain_9771,
           record_built_from_param_passed_to_keeping_callee_spec_9_7) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Keep(r: RS) K.KeepR := r; end Keep; "
        "public static method Put(s: string) Keep(new RS(s, 2)); end Put; ",
        "      Put(\"p\" + i.ToString()); ",
        "Console.WriteLine(K.KeepR.s.Length); "));
    didNotCrash(r, 0, "4\n");
}

// Control 1 (green on r30-c1) — a record built from the parameter into a
// local that is only read: it borrows, so the caller's release stays the only
// one and nothing leaks.
BEZEL_TEST(param_raw_store_retain_9771,
           control_local_only_record_from_param_borrows_spec_9_7) {
    auto r = runAotChecked(withSink(
        "public static method Put(s: string): int "
        "  var r := new RS(s, 2); return r.s.Length; end Put; ",
        "      var n := Put(\"p\" + i.ToString()); ",
        "Console.WriteLine(1); "));
    didNotCrash(r, 0, "1\n");
    assertNoLeak(r);
}

// Control 2 (green on r30-c1) — a temporary record built from the parameter
// and read inside its statement.
BEZEL_TEST(param_raw_store_retain_9771,
           control_temporary_record_from_param_read_in_statement_spec_9_7) {
    auto r = runAotChecked(withSink(
        "public static method Put(s: string): int => new RS(s, 2).s.Length; ",
        "      var n := Put(\"p\" + i.ToString()); ",
        "Console.WriteLine(1); "));
    didNotCrash(r, 0, "1\n");
    assertNoLeak(r);
}
