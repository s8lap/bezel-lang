// Spec-derived regression tests for issue #9520 — the no-selector
// `MinOrNull()` / `MaxOrNull()` do not enforce `T: IComparable<T>`
// (stdlib §5.1) for an ENUM element that states no order (spec §14.2
// *Interface conformance* rule 4 / §10.5 *Ordering*, v0.360).
//
// THE RULE. stdlib §5.1 (v0.360) declares the nullable no-selector pair in the
// SAME constrained block as `Min()` / `Max()`:
//     public extension IEnumerable<T> where T: IComparable<T>
//       public method Min(): T;
//       public method Max(): T;
//       public method MinOrNull(): T?;
//       public method MaxOrNull(): T?;
// so the bound is the SAME constraint on the SAME element type, and the §14.2
// *Interface conformance* rule 4 test is the SAME test: an enum satisfies
// `IComparable<Self>` only by LISTING it and declaring `CompareTo`. An enum that
// lists no interface states no order (spec §10.5: "An enum has no intrinsic
// ordering. […] An enum that wants an order states it"), so it does NOT satisfy
// the bound and the call must be refused AT THE CALL — as #9471 already refuses
// `Min()` / `Max()` and the SELECTOR form.
//
// WHAT WAS BROKEN. The call was ADMITTED and answered by the enum's ORDINAL — a
// silently chosen order the program never stated. MEASURED on the base
// (r30-c1 @ d82bbbcb7), the issue's repro verbatim: it compiled, exit 0, and
// printed `0` (the ORDINAL minimum, `A`).
//
// Every receiver family reads ONE gate: the concrete collection, the LAZY
// source (`Where(...)`), and the vtable-backed `IEnumerable<T>`. The rows below
// pin each. The CONFORMING enum is admitted and ordered by its own `CompareTo`
// in the codegen suite `minmax_ornull_enum_compareto_9503`.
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

namespace {

// The issue's own enum, VERBATIM: lists NO interface, so it states no order.
const char* kPlain =
    "module M;\n"
    "public enum Plain\n"
    "  A, B, C;\n"
    "end Plain;\n";

// True when a diagnostic ON LINE `line` contains `needle`. The driver's
// captured stderr is one blob, so the line is read out of its text.
bool reportsAtLine(const JitResult& r, int line, const char* needle) {
    const std::string prefix = ":" + std::to_string(line) + ":";
    const std::string want(needle);
    for (const auto& d : r.diagnostics.diagnostics()) {
        std::size_t pos = 0;
        while ((pos = d.message.find(prefix, pos)) != std::string::npos) {
            const std::size_t end = d.message.find('\n', pos);
            const std::string text =
                d.message.substr(pos, end == std::string::npos
                                          ? std::string::npos
                                          : end - pos);
            if (text.find(want) != std::string::npos) return true;
            pos += prefix.size();
        }
    }
    return false;
}

}  // namespace

// ── Row 1: THE ISSUE'S REPRO, VERBATIM ─────────────────────────────────────
// RED WITHOUT THE FIX: the base compiled and ran it (exit 0, prints `0`), so
// `r.ran` was true. The call is on line 8.
BEZEL_TEST(sema_minmax_ornull_enum_icomparable_9520,
           the_issues_own_repro_is_rejected_spec_5_1) {
    auto r = runAot(std::string(kPlain) +
                    "public class Program\n"
                    "  public static method Main()\n"
                    "    var lv := new Array<Plain>(); lv.Add(Plain.B); "
                    "lv.Add(Plain.C); lv.Add(Plain.A);\n"
                    "    var mn := lv.MinOrNull();\n"
                    "    Console.WriteLine(int(mn ?? Plain.A));\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, 8,
        "MinOrNull() requires the element type to implement IComparable<T> "
        "(stdlib §5.1 / §14.2 / #1198 / #9520); Plain does not implement "
        "IComparable<T>."));
}

// ── Row 2: the `MaxOrNull` twin, on its own ────────────────────────────────
// RED WITHOUT THE FIX: the program compiled and ran on the base.
BEZEL_TEST(sema_minmax_ornull_enum_icomparable_9520,
           max_or_null_over_a_plain_enum_is_rejected_spec_5_1) {
    auto r = runAot(std::string(kPlain) +
                    "public class Program\n"
                    "  public static method Main()\n"
                    "    var lv := new Array<Plain>(); lv.Add(Plain.B); "
                    "lv.Add(Plain.C); lv.Add(Plain.A);\n"
                    "    var mx := lv.MaxOrNull();\n"
                    "    Console.WriteLine(int(mx ?? Plain.A));\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, 8,
        "MaxOrNull() requires the element type to implement IComparable<T> "
        "(stdlib §5.1 / §14.2 / #1198 / #9520); Plain does not implement "
        "IComparable<T>."));
}

// ── Row 3: the LAZY receiver (stdlib §5) ───────────────────────────────────
// `Where(...)` yields a lazy `IEnumerable<Plain>`; the same bound applies.
// RED WITHOUT THE FIX: admitted on the base.
BEZEL_TEST(sema_minmax_ornull_enum_icomparable_9520,
           lazy_receiver_min_or_null_over_a_plain_enum_is_rejected_spec_5_1) {
    auto r = runAot(std::string(kPlain) +
                    "public class Program\n"
                    "  public static method Main()\n"
                    "    var lv := new Array<Plain>(); lv.Add(Plain.B); "
                    "lv.Add(Plain.C); lv.Add(Plain.A);\n"
                    "    var mn := lv.Where(lambda(x) => true).MinOrNull();\n"
                    "    Console.WriteLine(int(mn ?? Plain.A));\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, 8, "MinOrNull() requires the element type to implement "
              "IComparable<T>"));
    BEZEL_EXPECT_TRUE(reportsAtLine(r, 8, "Plain does not implement"));
}

// ── Row 4: the vtable-backed `IEnumerable<T>` receiver (stdlib §4.12) ───────
// A parameter typed `IEnumerable<Plain>` is the third receiver family.
// RED WITHOUT THE FIX: admitted on the base.
BEZEL_TEST(sema_minmax_ornull_enum_icomparable_9520,
           iterable_interface_receiver_max_or_null_over_a_plain_enum_is_rejected_spec_5_1) {
    auto r = runAot(std::string(kPlain) +
                    "public class Program\n"
                    "  public static method Top(xs: IEnumerable<Plain>)\n"
                    "    var mx := xs.MaxOrNull();\n"
                    "    Console.WriteLine(int(mx ?? Plain.A));\n"
                    "  end Top;\n"
                    "  public static method Main()\n"
                    "    var lv := new Array<Plain>(); lv.Add(Plain.B);\n"
                    "    Top(lv);\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, 7, "MaxOrNull() requires the element type to implement "
              "IComparable<T>"));
    BEZEL_EXPECT_TRUE(reportsAtLine(r, 7, "Plain does not implement"));
}
