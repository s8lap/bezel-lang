// Spec-derived regression tests for issue #9503 — the no-selector
// `Array<T>.MinOrNull()` / `MaxOrNull()` over an ENUM that declares `CompareTo`
// order by the ORDINAL, not by the `CompareTo` (stdlib §5.1 / §2.8, spec §10.5,
// v0.360).
//
// THE RULE. stdlib §5.1 (v0.360) declares
//     public extension IEnumerable<T> where T: IComparable<T>
//       public method MinOrNull(): T?;       // null if empty
//       public method MaxOrNull(): T?;       // null if empty
// so the ORDER is the ELEMENT's own `IComparable<T>.CompareTo` (stdlib §2.8:
// "`a.CompareTo(b)` returns a negative number if `a < b`, zero if equal, a
// positive number if `a > b`"), and an ENUM that lists `IComparable<Self>` and
// declares the matching `CompareTo` satisfies the bound (spec §14.2 rule 4;
// spec §10.5 *Ordering*: an enum states its order "on the type … by
// implementing `IComparable<E>`").
//
// THE DEFECT. An enum lowers to its UNDERLYING INTEGER (§10.3), and the
// `MinOrNull`/`MaxOrNull` arm is a SEPARATE arm from the `Min()`/`Max()` arm
// #9443 fixed, so the nullable form compared the ORDINAL. MEASURED on the base
// (r30-c1 @ d82bbbcb7), the issue's repro verbatim printed `min 0` / `max 2`
// where the `CompareTo` order answers `min 2` / `max 0`.
//
// The rows are on the AOT oracle (the real driver), not the deprecated
// in-process JIT harness.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's own enum, VERBATIM: its `CompareTo` REVERSES the declaration
// order, so the MINIMUM is `High` (ordinal 2) and the MAXIMUM is `Low`
// (ordinal 0).
const char* kPrio =
    "module M;\n"
    "enum Prio: IComparable<Prio>\n"
    "  Low, Medium, High;\n"
    "\n"
    "  public method CompareTo(other: Prio): int =>\n"
    "    (if int(this) < int(other) then 1\n"
    "     elif int(this) > int(other) then -1\n"
    "     else 0);\n"
    "end Prio;\n";

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// ── Row 1: THE ISSUE'S REPRO, VERBATIM ─────────────────────────────────────
// RED WITHOUT THE FIX: the base printed `min 0` / `max 2` (the ORDINAL).
BEZEL_TEST(codegen_minmax_ornull_enum_compareto_9503,
           the_issues_own_repro_orders_by_the_enums_own_compare_to) {
    auto r = runAot(std::string(kPrio) +
                    "public class Program\n"
                    "  public static method Main(): int\n"
                    "    using var a := new Array<Prio>(3, Prio.Low);\n"
                    "    a[0] := Prio.Low; a[1] := Prio.High; a[2] := Prio.Medium;\n"
                    "    var mn := a.MinOrNull();\n"
                    "    var mx := a.MaxOrNull();\n"
                    "    Console.WriteLine(\"min \" + int(mn!).ToString());\n"
                    "    Console.WriteLine(\"max \" + int(mx!).ToString());\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("min 2\nmax 0\n"));
}

// ── Row 2: the LAZY receiver (stdlib §5) ───────────────────────────────────
// A `Where(...)` source materializes then runs the SAME arm.
// RED WITHOUT THE FIX: the ORDINAL's `min 0` / `max 2`.
BEZEL_TEST(codegen_minmax_ornull_enum_compareto_9503,
           lazy_receiver_orders_by_the_enums_own_compare_to) {
    auto r = runAot(std::string(kPrio) +
                    "public class Program\n"
                    "  public static method Main(): int\n"
                    "    using var a := new Array<Prio>(3, Prio.Low);\n"
                    "    a[0] := Prio.Low; a[1] := Prio.High; a[2] := Prio.Medium;\n"
                    "    var mn := a.Where(lambda(x) => true).MinOrNull();\n"
                    "    var mx := a.Where(lambda(x) => true).MaxOrNull();\n"
                    "    Console.WriteLine(\"min \" + int(mn!).ToString());\n"
                    "    Console.WriteLine(\"max \" + int(mx!).ToString());\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("min 2\nmax 0\n"));
}

// ── Row 3: the vtable-backed `IEnumerable<T>` receiver (stdlib §4.12) ───────
// RED WITHOUT THE FIX: the ORDINAL's `min 0` / `max 2`.
BEZEL_TEST(codegen_minmax_ornull_enum_compareto_9503,
           iterable_interface_receiver_orders_by_the_enums_own_compare_to) {
    auto r = runAot(std::string(kPrio) +
                    "public class Program\n"
                    "  public static method Top(xs: IEnumerable<Prio>)\n"
                    "    var mn := xs.MinOrNull();\n"
                    "    var mx := xs.MaxOrNull();\n"
                    "    Console.WriteLine(\"min \" + int(mn!).ToString());\n"
                    "    Console.WriteLine(\"max \" + int(mx!).ToString());\n"
                    "  end Top;\n"
                    "  public static method Main(): int\n"
                    "    using var a := new Array<Prio>(3, Prio.Low);\n"
                    "    a[0] := Prio.Low; a[1] := Prio.High; a[2] := Prio.Medium;\n"
                    "    Top(a);\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("min 2\nmax 0\n"));
}

// ── Row 4: the memory-safety leg + the EMPTY source (CHECKED oracle, 200x) ──
// The order is asserted in a 200-iteration loop that allocates an
// `Array<Prio>` each time, under AddressSanitizer plus LeakSanitizer; the
// empty source answers `null` for both forms (stdlib §5.1: "null if empty").
// RED WITHOUT THE FIX: the ORDINAL's order (the sum would be 400, not 4000).
BEZEL_TEST(codegen_minmax_ornull_enum_compareto_9503,
           enum_min_max_or_null_over_200_iterations_leaks_nothing) {
    auto r = runAotChecked(std::string(kPrio) +
                           "public class Program\n"
                           "  public static method Main(): int\n"
                           "    var total := 0;\n"
                           "    for var i in 0..<200 do\n"
                           "      using var a := new Array<Prio>(3, Prio.Low);\n"
                           "      a[0] := Prio.Low; a[1] := Prio.High; "
                           "a[2] := Prio.Medium;\n"
                           "      total := total + int(a.MinOrNull()!) * 10 "
                           "+ int(a.MaxOrNull()!);\n"
                           "    end for;\n"
                           "    using var e := new Array<Prio>();\n"
                           "    Console.WriteLine(total);\n"
                           "    Console.WriteLine(e.MinOrNull() = null);\n"
                           "    Console.WriteLine(e.MaxOrNull() = null);\n"
                           "    return 0;\n"
                           "  end Main;\n"
                           "end Program;\n");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // Each iteration adds min*10 + max: by the enum's own `CompareTo` that is
    // 2*10 + 0 = 20, so 200 iterations total 4000; the ORDINAL's order would
    // add 0*10 + 2 = 2 and total 400.
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("4000\nTrue\nTrue\n"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}
