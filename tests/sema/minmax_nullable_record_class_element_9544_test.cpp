// Spec-derived regression tests for issue #9544 — the no-selector `Max()` /
// `Min()` over an `Array<Rec?>` (a NULLABLE RECORD element) is ADMITTED by
// sema and reaches CODEGEN, which emits malformed IR and aborts the compiler
// with an LLVM IR verification failure, instead of being refused at the call
// (stdlib §5.1, spec §14.2, v0.360). The NULLABLE CLASS element
// (`Array<Cls?>.Max()`) was ADMITTED outright and compiled.
//
// THE RULE. stdlib §5.1 declares the no-selector form as
//     public extension IEnumerable<T> where T: IComparable<T>
//       public method Min(): T;  public method Max(): T;
//       public method MinOrNull(): T?;  public method MaxOrNull(): T?;
// and spec §14.2 reads a bound naming a class or an interface as admitting
// "only non-nullable substitutions": "A type-bound constraint — naming a class
// or interface — implies non-null T. A nullable type `MyClass?` or `IFoo?` is
// distinct from its non-nullable form (§7.1) and a `null` value satisfies no
// interface contract". `T` is the RECEIVER'S ELEMENT type, so `T = Rec?` cannot
// satisfy the bound — the record's own `IComparable<Rec>` does not reach
// `IComparable<Rec?>`. #9537 refused the ENUM family; this is the record and
// class family, through the same gate (`linqNoSelectorEnumNotComparable`).
//
// WHAT WAS BROKEN. MEASURED on the base (r30-c1 @ 1ac80f562), the issue's
// repro VERBATIM:
//
//     Both operands to ICmp instruction are not of the same type!
//       %25 = icmp sgt { i8, %record.Rec } %22, i32 %24
//     bezelc: codegen error: IR verification failed
//
// The rows are on the AOT oracle (the real driver).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's own record, VERBATIM: it lists `IComparable<Rec>` and declares
// `CompareTo`, so the RECORD has an order — the nullable ELEMENT is refused
// for the nullable reason alone.
const char* kRec =
    "module M;\n"
    "public record Rec: IComparable<Rec>\n"
    "  public method CompareTo(other: Rec): int\n"
    "    return 0;\n"
    "  end CompareTo;\n"
    "end Rec;\n";

// A class with the same shape.
const char* kCls =
    "module M;\n"
    "public class Cls: IComparable<Cls>\n"
    "  public v: int;\n"
    "  public constructor(v: int) this.v := v; end constructor;\n"
    "  public method CompareTo(other: Cls): int\n"
    "    return 0;\n"
    "  end CompareTo;\n"
    "end Cls;\n";

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

int lineOf(const std::string& src, const std::string& needle) {
    const auto pos = src.find(needle);
    if (pos == std::string::npos) return -1;
    int line = 1;
    for (std::size_t i = 0; i < pos; ++i)
        if (src[i] == '\n') ++line;
    return line;
}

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

// `method` is the called member; `callText` locates its line; `elem` is the
// spelled nullable element.
void expectRefusedAtCall(const JitResult& r, const std::string& src,
                         const char* callText, const char* method,
                         const char* elem) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    const int line = lineOf(src, callText);
    BEZEL_EXPECT_TRUE(line > 0);
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, line, (std::string(method) + "() ").c_str()));
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, line, (std::string("`") + elem + "` does not implement IComparable<T>")
                     .c_str()));
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, line,
        "a class or interface bound admits only non-nullable substitutions "
        "(spec §14.2)"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("IR verification failed") ==
                      std::string::npos);
}

}  // namespace

// ── Row 1: THE ISSUE'S REPRO, VERBATIM ─────────────────────────────────────
// RED WITHOUT THE FIX: the compile ABORTED with the IR verification failure.
BEZEL_TEST(sema_minmax_nullable_record_element_9544,
           the_issues_own_repro_is_rejected_spec_14_2) {
    const std::string src = std::string(kRec) +
                            "public class Program\n"
                            "  public static method Main()\n"
                            "    var lv := new Array<Rec?>(); lv.Add(new Rec()); "
                            "lv.Add(null);\n"
                            "    var m := lv.Max();\n"
                            "  end Main;\n"
                            "end Program;\n";
    auto r = runAot(src);
    expectRefusedAtCall(r, src, "lv.Max()", "Max", "Rec?");
}

// ── Row 2: the `Min()` twin ────────────────────────────────────────────────
// RED WITHOUT THE FIX: the same abort (`icmp slt`).
BEZEL_TEST(sema_minmax_nullable_record_element_9544,
           the_min_twin_is_rejected_spec_14_2) {
    const std::string src = std::string(kRec) +
                            "public class Program\n"
                            "  public static method Main()\n"
                            "    var lv := new Array<Rec?>(); lv.Add(new Rec()); "
                            "lv.Add(null);\n"
                            "    var m := lv.Min();\n"
                            "  end Main;\n"
                            "end Program;\n";
    auto r = runAot(src);
    expectRefusedAtCall(r, src, "lv.Min()", "Min", "Rec?");
}

// ── Row 3: the LAZY receiver ───────────────────────────────────────────────
// RED WITHOUT THE FIX: the same abort.
BEZEL_TEST(sema_minmax_nullable_record_element_9544,
           the_lazy_receiver_is_rejected_spec_14_2) {
    const std::string src =
        std::string(kRec) +
        "public class Program\n"
        "  public static method Main()\n"
        "    var lv := new Array<Rec?>(); lv.Add(new Rec()); lv.Add(null);\n"
        "    var m := lv.Where(lambda(x) => true).Max();\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAot(src);
    expectRefusedAtCall(r, src, ".Max()", "Max", "Rec?");
}

// ── Row 4: the vtable-backed `IEnumerable<Rec?>` receiver ──────────────────
// RED WITHOUT THE FIX: the same abort.
BEZEL_TEST(sema_minmax_nullable_record_element_9544,
           an_ienumerable_local_receiver_is_rejected_spec_14_2) {
    const std::string src =
        std::string(kRec) +
        "public class Program\n"
        "  public static method Main()\n"
        "    var lv := new Array<Rec?>(); lv.Add(new Rec()); lv.Add(null);\n"
        "    var e: IEnumerable<Rec?> := lv;\n"
        "    var m := e.Max();\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAot(src);
    expectRefusedAtCall(r, src, "e.Max()", "Max", "Rec?");
}

// ── Row 5: `MaxOrNull()` / `MinOrNull()` sit in the same §5.1 block ────────
// They have no selector overload, so the remedy names the `Select(selector)`
// composition (as #9520's refusal does). On the base codegen refused them with
// #2783's "not yet implemented for this element type" — a §5.1-shaped message
// for a §14.2 violation.
//
// RED WITHOUT THE FIX: the diagnostic is #2783's, not the §14.2 refusal.
BEZEL_TEST(sema_minmax_nullable_record_element_9544,
           the_ornull_forms_are_rejected_spec_14_2) {
    const std::string src = std::string(kRec) +
                            "public class Program\n"
                            "  public static method Main()\n"
                            "    var lv := new Array<Rec?>(); lv.Add(new Rec()); "
                            "lv.Add(null);\n"
                            "    var m := lv.MaxOrNull();\n"
                            "    var n := lv.MinOrNull();\n"
                            "  end Main;\n"
                            "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, lineOf(src, "lv.MaxOrNull()"),
        "MaxOrNull() requires the element type to implement IComparable<T>"));
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, lineOf(src, "lv.MinOrNull()"),
        "MinOrNull() requires the element type to implement IComparable<T>"));
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, lineOf(src, "lv.MaxOrNull()"),
        "`Rec?` does not implement IComparable<T>"));
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, lineOf(src, "lv.MaxOrNull()"),
        "Use Select(selector).MaxOrNull() instead."));
}

// ── Row 6: the NULLABLE CLASS element ──────────────────────────────────────
// On the base `Array<Cls?>.Max()` COMPILED (nothing refused it); §14.2 says a
// class bound "admits only non-nullable substitutions".
//
// RED WITHOUT THE FIX: the program compiled and ran.
BEZEL_TEST(sema_minmax_nullable_record_element_9544,
           a_nullable_class_element_is_rejected_spec_14_2) {
    const std::string src = std::string(kCls) +
                            "public class Program\n"
                            "  public static method Main()\n"
                            "    using var a := new Cls(1);\n"
                            "    var lv := new Array<Cls?>(); lv.Add(a); lv.Add(null);\n"
                            "    var m := lv.Max();\n"
                            "  end Main;\n"
                            "end Program;\n";
    auto r = runAot(src);
    expectRefusedAtCall(r, src, "lv.Max()", "Max", "Cls?");
}

// ── Row 7: the named boundary control (lane contract §7) ───────────────────
// What the fix must NOT refuse: a NON-NULL comparable record and class element
// ordered by their own `CompareTo` (`Max()` / `Min()`, eager and lazy), and
// the SELECTOR form over a NULLABLE element (the bound falls on the selector's
// `U`, not on `T`). GREEN on the base; RED under a plausible wrong fix that
// refuses every record / class element, or the selector form. Loops 200 times
// under the CHECKED AOT path (ASan + LSan).
BEZEL_TEST(sema_minmax_nullable_record_element_9544,
           a_non_null_element_and_the_selector_form_are_still_admitted_spec_5_1) {
    auto r = runAotChecked(
        "module M;\n"
        "public record Rec(n: int): IComparable<Rec>\n"
        "  public method CompareTo(other: Rec): int =>\n"
        "    (if n < other.n then -1 elif n > other.n then 1 else 0);\n"
        "end Rec;\n"
        "public class Cls: IComparable<Cls>\n"
        "  public v: int;\n"
        "  public constructor(v: int) this.v := v; end constructor;\n"
        "  public method CompareTo(other: Cls): int =>\n"
        "    (if this.v < other.v then -1 elif this.v > other.v then 1 else 0);\n"
        "end Cls;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var rs := new Array<Rec>();\n"
        "      rs.Add(new Rec(3)); rs.Add(new Rec(7));\n"
        "      total := total + rs.Max().n + rs.Where(lambda(x) => true).Min().n;\n"
        "      var nq := new Array<Rec?>(); nq.Add(new Rec(3)); nq.Add(null);\n"
        "      total := total + nq.Max(lambda(x) => 1);\n"
        "      using var c1 := new Cls(2); using var c2 := new Cls(9);\n"
        "      var cs := new Array<Cls>(); cs.Add(c1); cs.Add(c2);\n"
        "      total := total + cs.Max().v;\n"
        "    end for;\n"
        "    Console.WriteLine(total);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // per iteration: 7 + 3 + 1 + 9 = 20; times 200.
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("4000\n"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: LeakSanitizer") ==
                      std::string::npos);
}
