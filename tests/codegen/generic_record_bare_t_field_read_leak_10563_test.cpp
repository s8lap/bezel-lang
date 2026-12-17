// fix #10563 — a generic record's bare-`T` field read at `T = string` leaks
// one string per read; the record's SOURCE local is never released.
//
// SPEC (v0.361).
//   * §28.9 *Runtime-managed types*: `string` is runtime-managed — "the
//     type's lifetime is managed by the runtime without user involvement" —
//     so a string's memory is reclaimed, and a read of a member may neither
//     leak it nor release it twice.
//   * §9.7 *Records and disposal*: a record's reference-typed fields are
//     BORROWS; the record's synthesized positional constructor stores the
//     argument RAW, so the SOURCE keeps its own +1 and releases it at the
//     SOURCE's scope end, and the record's own reference dies with the
//     record.
//   * §28.3 *Local variables, ownership and borrows*: a local holding a
//     runtime-managed reference is discharged at its scope end.
//   * §14.1: an instantiation is "the constructed type or constructed member
//     obtained by substituting type arguments for its type parameters" — so
//     a member of a generic type is read AT THE INSTANTIATION.
//   * §28.3.5 *Bare-type-parameter returns*, row 5: a call whose declared
//     return type is a bare type parameter is classified at every
//     instantiation; "at value/runtime-managed substitutions no borrow" —
//     the call's result is the CALLER's, so the receiver's payload is not
//     aliased by it.
//
// THE DEFECT. Two independent arms of one symptom, both in the walk that
// decides whether a record LOCAL escapes its scope
// (`Emitter::recordLocalStrictlyCallBounded`):
//
//   M1 — a STORAGE READ of the record's string field (`r.A`) read as an
//        ESCAPE. The record-local mode never asked the walk with the #9771
//        `stringFieldArgsAreReads` relaxation, which admits a string storage
//        read in a position that takes its own reference (a local binding, a
//        string field store, a plain call argument). The walk therefore
//        declined the record-borrow mapping, the string walk read the
//        CONSTRUCTION ARGUMENT as an escape, and the SOURCE local's
//        scope-end release stayed DISARMED — one string leaked per read.
//        The arm is not generic-specific: the NON-generic twin leaks too.
//
//   M2 — a member of a GENERIC type declares its result and its fields at
//        the type parameter (`Get(): T => A` over `record R<T>(A: T)`), and
//        the receiver verdict read the DECLARATION: a result of `T` is
//        neither a `string` nor a scalar, so the receiver's own field read
//        read as an escape. At the instantiation `T` is `string`, and
//        §28.3.5's row 5 makes the call's result the CALLER's.
//
// ORACLE. `runAotChecked` — the strict AOT path with the checked runtime, so
// an over-release aborts and a leak is counted by LeakSanitizer. Every row
// loops 200 times. The RED-on-base figures were MEASURED on r30-c1 @
// 51ef547da with the same programs under `--sanitize=address`.
//
// THE COUNT VARIES, THE VERDICT DOES NOT. In an already-leaking cell the leak
// COUNT moves by one iteration's worth between runs of the SAME binary (the
// same program measures 7253 B / 398 allocations or 7290 B / 400, run to run),
// so these rows pin the VERDICT — a leak is present — and not a byte count.
//
// ROWS. Every row is RED on the base. The two shapes that are green on the
// base (the non-generic GETTER twin and `T = int`) are NOT gtest rows — a
// green-on-both row pins nothing (CLAUDE.md, *Test and oracle rules*) — and
// are left in the lane's probe directory under `corpus-candidates/`.
//
//   * generic_record_bare_t_field_read_leak_10563
//       The issue's literal repro: `var g := r.A;` over `R<string>`.
//       RED on the base: 7253 B / 398 allocations over 200 iterations.
//   * generic_record_bare_t_getter_leak_10563
//       The issue's second shape: `var g := r.Get();` with `Get(): T => A`.
//       RED on the base: 7253 B / 398 allocations.
//   * generic_record_bare_t_field_read_passed_on_leak_10563
//       The same read PASSED ON to a by-value `string` parameter.
//       RED on the base: 7253 B / 398 allocations. Catches a fix that only
//       repairs the local-binding position.
//   * non_generic_record_string_field_read_leak_10563
//       The NON-generic twin of the first row — the issue reports the
//       non-generic twin as clean, and that is true of its GETTER twin but
//       NOT of its FIELD-READ twin, which leaks the same way.
//       RED on the base: 7290 B / 400 allocations (7253 B / 398 on a later
//       base — the count varies as above).
//
// The wrong fix each row catches is named in the commit body.

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program compiled, linked and ran to completion with the exact output,
// and neither AddressSanitizer nor the §28.9 over-release check fired.
void ranWith(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes (LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0).
void assertNoLeak(const JitResult& r) {
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// ---------------------------------------------------------------------------
// The issue's literal repro: a GENERIC positional record instantiated at
// `string`, and its bare-`T` field read into a local.
// RED on the base: 7253 B in 398 allocations (199 of the 200 payloads leak;
// the last one is released at program exit).
// ---------------------------------------------------------------------------
BEZEL_TEST(generic_record_bare_t_field_read_leak_10563,
           issue_10563_literal_repro_spec_28_9_9_7_28_3) {
    const std::string src =
        "module M;\n"
        "public record R<T>(A: T)\n"
        "  public method Get(): T => A;\n"
        "end R;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      var r := new R<string>(s);\n"
        "      var g := r.A;\n"
        "      t := t + g.Length;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    JitResult r = bezel::test::runAotChecked(src);
    ranWith(r, "690\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// The issue's second shape: the SAME field read RETURNED by a member whose
// declared result is the bare type parameter (`Get(): T => A`).
// RED on the base: 7253 B in 398 allocations.
// ---------------------------------------------------------------------------
BEZEL_TEST(generic_record_bare_t_getter_leak_10563,
           generic_getter_at_instantiation_spec_14_1_28_3_5) {
    const std::string src =
        "module M;\n"
        "public record R<T>(A: T)\n"
        "  public method Get(): T => A;\n"
        "end R;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      var r := new R<string>(s);\n"
        "      var g := r.Get();\n"
        "      t := t + g.Length;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    JitResult r = bezel::test::runAotChecked(src);
    ranWith(r, "690\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// The same field read PASSED ON to a by-value `string` parameter.
// RED on the base: 7253 B in 398 allocations.
// ---------------------------------------------------------------------------
BEZEL_TEST(generic_record_bare_t_field_read_passed_on_leak_10563,
           generic_field_read_passed_on_spec_28_3_28_9) {
    const std::string src =
        "module M;\n"
        "public record R<T>(A: T)\n"
        "end R;\n"
        "public class Program\n"
        "  public static method Consume(x: string): int => x.Length;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      var r := new R<string>(s);\n"
        "      t := t + Consume(r.A);\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    JitResult r = bezel::test::runAotChecked(src);
    ranWith(r, "690\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// The NON-generic twin of the first row. The issue reports the non-generic
// twin as clean; that is true of its GETTER twin (`Get(): string => A`) and
// NOT of its FIELD-READ twin, which leaks the same way — the walk declined
// the record-borrow mapping for the same reason.
// RED on the base: 7290 B in 400 allocations.
// ---------------------------------------------------------------------------
BEZEL_TEST(non_generic_record_string_field_read_leak_10563,
           non_generic_twin_field_read_spec_9_7_28_9) {
    const std::string src =
        "module M;\n"
        "public record R(A: string)\n"
        "end R;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var s := \"w\" + i.ToString();\n"
        "      var r := new R(s);\n"
        "      var g := r.A;\n"
        "      t := t + g.Length;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    JitResult r = bezel::test::runAotChecked(src);
    ranWith(r, "690\n");
    assertNoLeak(r);
}
