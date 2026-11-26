// fix #9473 (§9.5, §16.3, v0.360) — the `with` copy of a built-in RECORD,
// extended to `Range<T>`.
//
// THE DEFECT (#9473).  `Range<T>` is a compiler-INTRINSIC record — spec §16.3
// / stdlib §9.8: "`public record Range<T>: IEnumerable<T>`" — so §9.5's rule
// ("The source expression must be **record-typed**; `with` produces a copy
// with the named fields replaced — the original record value is unchanged")
// admits a `with` over a `Range<T>` source.  The compiler did not mint that
// copy, so the program was REJECTED with an honest diagnostic:
//
//     `with` requires a record-typed source; this source is record-typed
//     (`Range`) but the compiler does not yet copy this built-in record's
//     storage (§9.5) — construct the desired value directly instead
//
// (that decline is #9447's wording; the copy gap is this issue).
//
// THE FIX.  `Range<T>`'s DECLARED auto-property surface (spec §16.3 / stdlib
// §9.8) is
//
//     public readonly property Start: T?;              // null if open-ended low
//     public readonly property End: T?;                // null if open-ended high
//     public readonly property Step: long;             // default 1; signed
//     public readonly property IsEndInclusive: bool;   // true for `..`, false for `..<`
//     public pure readonly property IsOpenEnded: bool; // RECOMPUTED
//     public pure readonly property IsEmpty: bool;     // RECOMPUTED
//
// and its runtime layout is `{i64 start, i64 end, i64 step, i8 flags}`
// (`rangeStructType`, §9.8/#499): each endpoint is its T value sign-extended
// to i64, and the flags byte carries bit 0 = IsEndInclusive, bit 1 = the
// start side is open, bit 2 = the end side is open (§16.3 / §16.4 / #8637).
//
// The two RECOMPUTED properties have no backing storage, so §9.5's rule
// ("`with` targets any auto-property that has backing storage;
// expression-bodied (computed) properties are not valid targets", §9.5/#878)
// makes them NOT `with` targets — the USER record path's own rule.
//
// The copy is minted from the source's own storage with the NAMED components
// replaced: the two endpoints' slots, the step slot, and the flags byte (the
// `IsEndInclusive` bit and the two open-ended-side bits).  No constructor is
// invoked (§9.5: "`with` copies field values directly; it does not invoke the
// record's constructor").
//
// THE ROWS.  Every row below is RED on the base (r30-c1): the VALUE rows are
// rejected outright there (the copy gap), and the REJECTION rows carry the
// copy-gap diagnostic instead of the §9.5/#876 / §9.5/#878 / §5.1 one.

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"          // runAot / runAotChecked — AOT harness
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The plain AOT oracle: compile + link + run the program, capturing stdout.
JitResult run(const std::string& src) {
    return runAot(src);
}

// Every diagnostic of `r`, one per line — the channel the sanitizer's report
// and LSan's SUMMARY line arrive on.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// True iff `r` was rejected at compile time with a diagnostic carrying
// `needle`.
bool rejectedWith(const std::string& src, const std::string& needle) {
    auto r = runAot(src);
    if (r.ran || !r.diagnostics.hasErrors()) return false;
    return diagnosticText(r).find(needle) != std::string::npos;
}

} // namespace

// ---------------------------------------------------------------------------
// THE ISSUE'S REPRO.  §9.5: "`with` produces a copy with the named fields
// replaced — the original record value is unchanged."  The `End` component of
// the copy carries the replacement.
//
// RED on the base: the base REJECTS the program (the copy gap).
// ---------------------------------------------------------------------------
BEZEL_TEST(with_range_record_9473,
           the_issue_repro_copies_the_named_component_9_5) {
    auto r = run(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var r := 1..5; "
        "    var s := r with(End := 9); "
        "    Console.WriteLine($\"{s.End}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "9\n");
}

// ---------------------------------------------------------------------------
// The FIRST declared component — `Start: T?` (stdlib §9.8).  A present value
// replaces the endpoint AND clears the open-ended flag.
//
// RED on the base: the base REJECTS the program.
// ---------------------------------------------------------------------------
BEZEL_TEST(with_range_record_9473, start_replaces_the_source_start_9_5) {
    auto r = run(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var r := 1..5; "
        "    var s := r with(Start := 7); "
        "    Console.WriteLine($\"{s.Start}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "7\n");
}

// ---------------------------------------------------------------------------
// The `Step: long` component — §16.3: "`Step` is a signed 64-bit integer".
//
// RED on the base: the base REJECTS the program.
// ---------------------------------------------------------------------------
BEZEL_TEST(with_range_record_9473, step_replaces_the_source_step_9_5) {
    auto r = run(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var r := 1..5; "
        "    var s := r with(Step := 2); "
        "    Console.WriteLine($\"{s.Step}\"); "
        "    var total := 0; "
        "    for var x in s do total := total + x; end; "
        "    Console.WriteLine(total); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // The step is 2, so the range yields 1, 3 and 5.
    BEZEL_EXPECT_EQ(r.stdoutText, "2\n9\n");
}

// ---------------------------------------------------------------------------
// The `IsEndInclusive: bool` component — it lives in the layout's FLAGS byte
// (bit 0), not in a slot of its own.  §16.3's normative `Contains` formula:
// "`v = End` additionally excluded when `IsEndInclusive` is `false`".
//
// RED on the base: the base REJECTS the program.
// ---------------------------------------------------------------------------
BEZEL_TEST(with_range_record_9473,
           is_end_inclusive_replaces_the_source_flag_9_5) {
    auto r = run(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var r := 1..5; "
        "    var s := r with(IsEndInclusive := false); "
        "    Console.WriteLine(s.Contains(5)); "
        "    Console.WriteLine(s.Contains(4)); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "False\nTrue\n");
}

// ---------------------------------------------------------------------------
// A CHAINED `with` — the copy of a copy.  §9.5: "`with` produces a copy with
// the named fields replaced"; the source of the second `with` is the FIRST
// copy.
//
// RED on the base: the base REJECTS the program.
// ---------------------------------------------------------------------------
BEZEL_TEST(with_range_record_9473, a_chained_with_copies_the_copy_9_5) {
    auto r = run(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var r := 1..5; "
        "    var s := r with(Start := 2) with(End := 8); "
        "    Console.WriteLine($\"{s.Start}\"); "
        "    Console.WriteLine($\"{s.End}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2\n8\n");
}

// ---------------------------------------------------------------------------
// §9.5: "the original record value is unchanged".  The SOURCE keeps its own
// components after the copy.
//
// RED on the base: the base REJECTS the program.
// ---------------------------------------------------------------------------
BEZEL_TEST(with_range_record_9473, the_source_record_is_unchanged_9_5) {
    auto r = run(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var r := 1..5; "
        "    var s := r with(End := 9); "
        "    Console.WriteLine($\"{r.End}\"); "
        "    Console.WriteLine($\"{s.End}\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "5\n9\n");
}

// ---------------------------------------------------------------------------
// ONE program — a one-shot repro can hide under the sanitizer's noise (lane
// contract §8) — and it asserts the ACCUMULATED value on stdout (the total
// is 1800, over the 8-bit exit-code channel).
//
// RED on the base: the base REJECTS the program.
// ---------------------------------------------------------------------------
BEZEL_TEST(with_range_record_9473, with_over_200_iterations_is_leak_clean_9_5) {
    const std::string src =
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var total := 0; "
        "    for var i in 0..<200 do "
        "      var r := 1..5; "
        "      var s := r with(Step := 2); "
        "      for var x in s do total := total + x; end; "
        "    end; "
        "    Console.WriteLine(total); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(src);
    // The skip is LOUD, not absorbed (aot_result_asserts.hpp): a green row
    // that ran no sanitizer proves nothing.
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "1800\n");
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_TRUE(!sawSummary);
    BEZEL_EXPECT_EQ(leakedAllocs, 0ull);
    BEZEL_EXPECT_EQ(leakedBytes, 0ull);
}

// ---------------------------------------------------------------------------
// §9.5 / #878: a COMPUTED property has no backing storage and is not a valid
// `with` target.  `Range<T>`'s `IsEmpty` and `IsOpenEnded` are recomputed
// (stdlib §9.8), so they are rejected with the USER record path's own
// wording.
//
// RED on the base: the base rejects the program with the COPY-GAP
// diagnostic instead.
// ---------------------------------------------------------------------------
BEZEL_TEST(with_range_record_9473,
           a_computed_property_is_not_a_with_target_9_5) {
    const bool rejected = rejectedWith(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var r := 1..5; "
        "    var s := r with(IsEmpty := true); "
        "    return 0; "
        "  end Main; "
        "end Program;",
        "is a computed property and cannot be a `with` target");
    BEZEL_EXPECT_TRUE(rejected);
}

// ---------------------------------------------------------------------------
// §9.5 / #876: a name the record does not declare is rejected.
//
// RED on the base: the base rejects the program with the COPY-GAP
// diagnostic instead.
// ---------------------------------------------------------------------------
BEZEL_TEST(with_range_record_9473, an_undeclared_target_is_rejected_9_5) {
    const bool rejected = rejectedWith(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var r := 1..5; "
        "    var s := r with(Bogus := 1); "
        "    return 0; "
        "  end Main; "
        "end Program;",
        "does not exist in record `Range`");
    BEZEL_EXPECT_TRUE(rejected);
}

// ---------------------------------------------------------------------------
// §5.1 / #875: the replacement value must be assignable to the component's
// DECLARED type — `Start: T?` (stdlib §9.8) is an `int?`, and a `string` is
// not.
//
// RED on the base: the base rejects the program with the COPY-GAP
// diagnostic instead (the target was never validated).
// ---------------------------------------------------------------------------
BEZEL_TEST(with_range_record_9473,
           a_wrong_typed_replacement_is_rejected_9_5) {
    const bool rejected = rejectedWith(
        "module M; import System; "
        "public class Program "
        "  public static method Main(): int "
        "    var r := 1..5; "
        "    var s := r with(Start := \"not-an-int\"); "
        "    return 0; "
        "  end Main; "
        "end Program;",
        "not implicitly convertible to the target type");
    BEZEL_EXPECT_TRUE(rejected);
}
