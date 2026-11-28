// Spec-derived regression tests for issue #9521 — the no-selector
// `Array<T>.Min()` / `Max()` over an ENUM element is typed `int`, not the
// ELEMENT type `T` (stdlib §5.1, spec §14.2 *Interface conformance* rule 4,
// v0.360).
//
// THE RULE. stdlib §5.1 (v0.360) declares
//     public extension IEnumerable<T> where T: IComparable<T>
//       public method Min(): T;              // InvalidOperationException if empty
//       public method Max(): T;              // InvalidOperationException if empty
// so the RESULT is the ELEMENT type for every `T` the constraint admits —
// including an ENUM that lists `IComparable<Self>` and declares the matching
// public `CompareTo` (spec §14.2 rule 4). #8092 fixed the `DateTime` twin; the
// ENUM family was left on the `int` default, so the element's identity was lost
// at the use site (`mn = E.C` refused, `case mn of …` unwritable).
//
// MEASURED on the base (r30-c1 @ d82bbbcb7), the issue's repro verbatim: the
// last line `Console.WriteLine(mn = WithCmp.C)` was REFUSED — "operator `=`
// compares enum `WithCmp` with a non-enum operand".
//
// Every receiver family reads ONE verdict (`enumSelfComparable`): the concrete
// collection, the LAZY source, and the vtable-backed `IEnumerable<T>`.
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
// order for `C` — `C` is the smallest, every other pair compares as "greater"
// — so the MINIMUM is `C` (ordinal 2).
const char* kWithCmp =
    "module M;\n"
    "public enum WithCmp: IComparable<WithCmp>\n"
    "  A, B, C;\n"
    "  public method CompareTo(other: WithCmp): int =>\n"
    "    (if this = other then 0 else (if this = WithCmp.C then -1 else 1));\n"
    "end WithCmp;\n";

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
// RED WITHOUT THE FIX: the base REFUSED the last line (`mn = WithCmp.C`), so
// `r.ran` was false.
BEZEL_TEST(codegen_minmax_enum_result_type_9521,
           the_issues_own_repro_types_the_result_as_the_element_spec_5_1) {
    auto r = runAot(std::string(kWithCmp) +
                    "public class Program\n"
                    "  public static method Main()\n"
                    "    var lv := new Array<WithCmp>(); lv.Add(WithCmp.B); "
                    "lv.Add(WithCmp.C); lv.Add(WithCmp.A);\n"
                    "    var mn := lv.Min();\n"
                    "    var x: int := int(mn);\n"
                    "    Console.WriteLine(x);\n"
                    "    Console.WriteLine(mn = WithCmp.C);\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("2\nTrue\n"));
}

// ── Row 2: `Max()` is typed the element too, and an ANNOTATED local binds ───
// `var mx: WithCmp := lv.Max();` is only well-typed when the call IS a
// `WithCmp`. RED WITHOUT THE FIX: the `int`-typed call is not convertible to
// the enum (§5.1), so the program was refused.
BEZEL_TEST(codegen_minmax_enum_result_type_9521,
           max_binds_to_an_annotated_enum_local_spec_5_1) {
    auto r = runAot(std::string(kWithCmp) +
                    "public class Program\n"
                    "  public static method Main()\n"
                    "    var lv := new Array<WithCmp>(); lv.Add(WithCmp.B); "
                    "lv.Add(WithCmp.C); lv.Add(WithCmp.A);\n"
                    "    var mx: WithCmp := lv.Max();\n"
                    "    Console.WriteLine(mx = WithCmp.B);\n"
                    "    Console.WriteLine(mx.CompareTo(WithCmp.C));\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // The maximum by `CompareTo` over B, C, A: seed B; `C.CompareTo(B)` is -1
    // (C is the smallest); `A.CompareTo(B)` is 1 -> A. So the maximum is `A`,
    // read back through the typed result: `mx = B` is False and
    // `mx.CompareTo(C)` is 1.
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("False\n1\n"));
}

// ── Row 3: the result is a value a `case` can match ────────────────────────
// RED WITHOUT THE FIX: `case mn of WithCmp.C => …` over an `int`-typed `mn`
// is refused.
BEZEL_TEST(codegen_minmax_enum_result_type_9521,
           the_result_can_be_matched_by_a_case_spec_5_1) {
    auto r = runAot(std::string(kWithCmp) +
                    "public class Program\n"
                    "  public static method Main()\n"
                    "    var lv := new Array<WithCmp>(); lv.Add(WithCmp.B); "
                    "lv.Add(WithCmp.C); lv.Add(WithCmp.A);\n"
                    "    var mn := lv.Min();\n"
                    "    case mn of\n"
                    "      WithCmp.C => Console.WriteLine(\"min is C\"),\n"
                    "      _ => Console.WriteLine(\"min is other\")\n"
                    "    end case;\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("min is C\n"));
}

// ── Row 4: the LAZY receiver (stdlib §5) ───────────────────────────────────
// RED WITHOUT THE FIX: the lazy twin's `int` default refused `mn = WithCmp.C`.
BEZEL_TEST(codegen_minmax_enum_result_type_9521,
           lazy_receiver_min_is_typed_the_element_spec_5_1) {
    auto r = runAot(std::string(kWithCmp) +
                    "public class Program\n"
                    "  public static method Main()\n"
                    "    var lv := new Array<WithCmp>(); lv.Add(WithCmp.B); "
                    "lv.Add(WithCmp.C); lv.Add(WithCmp.A);\n"
                    "    var mn := lv.Where(lambda(x) => true).Min();\n"
                    "    Console.WriteLine(mn = WithCmp.C);\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\n"));
}

// ── Row 5: the vtable-backed `IEnumerable<T>` receiver (stdlib §4.12) ───────
// RED WITHOUT THE FIX: the parameter-typed receiver was typed `int` too.
BEZEL_TEST(codegen_minmax_enum_result_type_9521,
           iterable_interface_receiver_min_is_typed_the_element_spec_5_1) {
    auto r = runAot(std::string(kWithCmp) +
                    "public class Program\n"
                    "  public static method Top(xs: IEnumerable<WithCmp>)\n"
                    "    var mn := xs.Min();\n"
                    "    Console.WriteLine(mn = WithCmp.C);\n"
                    "  end Top;\n"
                    "  public static method Main()\n"
                    "    var lv := new Array<WithCmp>(); lv.Add(WithCmp.B); "
                    "lv.Add(WithCmp.C); lv.Add(WithCmp.A);\n"
                    "    Top(lv);\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\n"));
}

// ── Row 6: the memory-safety leg (CHECKED oracle, 200 iterations) ───────────
// The typed result is read in a 200-iteration loop that allocates an
// `Array<WithCmp>` each time, under AddressSanitizer plus LeakSanitizer.
// RED WITHOUT THE FIX: the base refused `mn = WithCmp.C`.
BEZEL_TEST(codegen_minmax_enum_result_type_9521,
           enum_min_max_result_over_200_iterations_leaks_nothing) {
    auto r = runAotChecked(std::string(kWithCmp) +
                           "public class Program\n"
                           "  public static method Main(): int\n"
                           "    var hits := 0;\n"
                           "    for var i in 0..<200 do\n"
                           "      using var lv := new Array<WithCmp>();\n"
                           "      lv.Add(WithCmp.B); lv.Add(WithCmp.C); "
                           "lv.Add(WithCmp.A);\n"
                           "      var mn := lv.Min();\n"
                           "      if mn = WithCmp.C then hits := hits + 1; end;\n"
                           "    end for;\n"
                           "    Console.WriteLine(hits);\n"
                           "    return 0;\n"
                           "  end Main;\n"
                           "end Program;\n");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}
