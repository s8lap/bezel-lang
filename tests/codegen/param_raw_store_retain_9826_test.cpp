// fix #9826 (§9.7 *Records and disposal* / §14.1 / §28.3 *Bare-type-parameter
// returns* / §28.9 *Runtime-managed types*, v0.360): two raw-store shapes of
// a by-value `string` parameter that the #9771 retain left out, both a
// heap-use-after-free on r30-c1 (MEASURED, `bezelc --sanitize=address`, 200
// passes).
//
// A. A construction ASSIGNED to a plain local that is later stored
//    (`var r := ...; r := new RS(s, 2); K.KeepR := r;`). The #9771 scan
//    skipped every assignment whose target is a local; the construction now
//    follows the rule an initializer follows: it outlives the call exactly
//    when the local is not provably call-bounded, the assignment itself read
//    as a write of the local.
// B. A generic method whose `T` is bound to `string`
//    (`Put<T>(v: T): RG<T> => new RG<T>(v, 2)`). The #4254 return convention
//    (the caller keeps a returned record's `string` argument alive) is keyed
//    on the DECLARED return type, which names `T` and never `string`, so at
//    `T = string` the caller released the argument the returned record still
//    named, whether the record was stored, bound and read, or read inline.
//    The callee now retains the `T` parameter at the returned construction
//    when the active instantiation binds `T` to `string`.
//
// ORACLE. `runAotCheckedLenient` (generated-code ASan on; LeakSanitizer off)
// pins the use-after-free and the exact output. The control runs under
// `runAotChecked` (LeakSanitizer ON).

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
           "    var i := 0; var t := 0; "
           "    while i < 200 do " + body +
           "      i := i + 1; "
           "    end; " + tail +
           "  end Main; "
           "end Program;";
}

}  // namespace

// Row 1 — THE ISSUE'S SHAPE A: a construction assigned to a plain local,
// then the local stored.
BEZEL_TEST(param_raw_store_retain_9826,
           issue_repro_construction_assigned_to_local_then_stored_spec_9_7) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Put(s: string) "
        "  var r := new RS(\"\", 0); r := new RS(s, 2); K.KeepR := r; end Put; ",
        "      Put(\"p\" + i.ToString()); ",
        "Console.WriteLine(K.KeepR.s.Length); "));
    didNotCrash(r, 0, "4\n");
}

// Row 2 — the assigned local handed ON to a user callee that keeps it.
BEZEL_TEST(param_raw_store_retain_9826,
           construction_assigned_to_local_passed_to_keeping_callee_spec_9_7) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Keep(r: RS) K.KeepR := r; end Keep; "
        "public static method Put(s: string) "
        "  var r := new RS(\"\", 0); r := new RS(s, 2); Keep(r); end Put; ",
        "      Put(\"p\" + i.ToString()); ",
        "Console.WriteLine(K.KeepR.s.Length); "));
    didNotCrash(r, 0, "4\n");
}

// Row 3 — THE ISSUE'S SHAPE B: a generic method returning a record built
// from its `T` parameter, `T = string`, the result stored.
BEZEL_TEST(param_raw_store_retain_9826,
           issue_repro_generic_method_at_string_result_stored_spec_28_3) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Put<T>(v: T): RG<T> => new RG<T>(v, 2); ",
        "      K.KeepG := Put<string>(\"p\" + i.ToString()); ",
        "Console.WriteLine(K.KeepG.v.Length); "));
    didNotCrash(r, 0, "4\n");
}

// Row 4 — the same generic method, block body, the result bound to a local
// and read.
BEZEL_TEST(param_raw_store_retain_9826,
           generic_method_at_string_result_bound_and_read_spec_28_3) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Put<T>(v: T): RG<T> "
        "  return new RG<T>(v, 2); end Put; ",
        "      var x := Put<string>(\"p\" + i.ToString()); t := t + x.v.Length; ",
        "Console.WriteLine(t); "));
    didNotCrash(r, 0, "690\n");
}

// Row 5 — the same generic method, the result read inline.
BEZEL_TEST(param_raw_store_retain_9826,
           generic_method_at_string_result_read_inline_spec_28_3) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Put<T>(v: T): RG<T> => new RG<T>(v, 2); ",
        "      t := t + Put<string>(\"p\" + i.ToString()).v.Length; ",
        "Console.WriteLine(t); "));
    didNotCrash(r, 0, "690\n");
}

// Row 6 — the same generic method at two instantiations in one program
// (`int`, `string`): the retain is decided per instantiation, so the `int`
// one takes none (a retain of an `i32` would not even verify).
BEZEL_TEST(param_raw_store_retain_9826,
           generic_method_instantiated_at_int_and_string_spec_28_3) {
    auto r = runAotCheckedLenient(withSink(
        "public static method Put<T>(v: T): RG<T> => new RG<T>(v, 2); ",
        "      var a := Put<int>(i); t := t + a.v; "
        "      K.KeepG := Put<string>(\"p\" + i.ToString()); ",
        "Console.WriteLine(t + K.KeepG.v.Length); "));
    didNotCrash(r, 0, "19904\n");
}

// Control 1 (green on r30-c1) — a construction assigned to a local that is
// only read: it borrows, so the caller's release stays the only one and
// nothing leaks. Red under a retain that fires on every assigned
// construction rather than on one whose local outlives the call.
BEZEL_TEST(param_raw_store_retain_9826,
           control_assigned_local_only_read_borrows_spec_9_7) {
    auto r = runAotChecked(withSink(
        "public static method Put(s: string): int "
        "  var r := new RS(\"\", 0); r := new RS(s, 2); return r.s.Length; "
        "end Put; ",
        "      var n := Put(\"p\" + i.ToString()); ",
        "Console.WriteLine(1); "));
    didNotCrash(r, 0, "1\n");
    assertNoLeak(r);
}
