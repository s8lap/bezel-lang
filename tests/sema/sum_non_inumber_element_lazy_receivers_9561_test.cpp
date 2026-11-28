// Spec-derived regression tests for issue #9561 — the no-selector `Sum()` over
// an `IEnumerable<Item>` (a vtable-backed receiver, a LAZY LINQ result, or a
// user `IEnumerable<T>` class) whose ELEMENT is a class that is not an
// `INumber<T>` is ADMITTED by sema and reaches CODEGEN, which emits malformed
// IR (`add i32 %47, ptr %46`) and aborts the compiler with an LLVM IR
// verification failure, instead of being refused at the call (stdlib §5.1,
// spec §2.19 / §14.2, v0.360).
//
// THE RULE. stdlib §5.1 declares the no-selector `Sum()` only in
//     public extension IEnumerable<T> where T: INumber<T>
//       public method Sum(): owned T;
// so an element type that is not an `INumber<T>` conformer (spec §2.19 names
// the eleven numeric primitives; §14.2 *Interface conformance* rule 1 admits a
// class only if it LISTS `INumber<Self>`) does not satisfy the bound, and the
// call is a COMPILE ERROR at the call — never a codegen abort.
//
// WHAT WAS BROKEN. The CONCRETE-collection receiver (`Array<Item>.Sum()`) has
// refused this since #4730 / #8339. The LAZY receiver (`a.Where(..).Sum()`) and
// the VTABLE-BACKED receiver (an `IEnumerable<Item>` local, a user class that
// implements `IEnumerable<Item>`) did not read that gate: they typed the call
// `int`, and codegen's accumulator built `add i32, ptr` — MEASURED on the base
// (r30-c1 @ 1ac80f562):
//
//     Both operands to a binary operator are not of the same type!
//       %48 = add i32 %47, ptr %46
//     bezelc: codegen error: IR verification failed
//
// THE GATE. `linqNoSelectorSumNotNumber` (src/sema/ExprTypecheck_Calls.cpp) is
// the concrete arm's gate moved into ONE member function, read by the
// concrete, lazy and vtable-backed receiver arms — so the three families
// cannot disagree about which element has a sum.
//
// The rows below are on the AOT oracle (the real driver), not the deprecated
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

// A class that lists no `INumber` — the issue's own element type.
const char* kItem =
    "module Conf;\n"
    "public class Item\n"
    "  public v: int;\n"
    "  public constructor(v: int) this.v := v; end constructor;\n"
    "end Item;\n";

// The issue's user `IEnumerable<Item>` implementation, VERBATIM.
const char* kUserSource =
    "public class IEnum: IEnumerator<Item>\n"
    "  private _i: int := 0;\n"
    "  private owned _it: Item := new Item(1);\n"
    "  public constructor() end constructor;\n"
    "  public method MoveNext(): bool\n"
    "    if _i >= 1 then return false; end;\n"
    "    _i := _i + 1;\n"
    "    return true;\n"
    "  end MoveNext;\n"
    "  public property Current: Item => _it;\n"
    "end IEnum;\n"
    "public class ISource: IEnumerable<Item>\n"
    "  public constructor() end constructor;\n"
    "  public method GetEnumerator(): owned IEnumerator<Item>\n"
    "    return new IEnum();\n"
    "  end GetEnumerator;\n"
    "end ISource;\n";

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The 1-based line of the first `needle` in `src` — the call's line, so a row
// pins the diagnostic AT THE CALL rather than anywhere in the output.
int lineOf(const std::string& src, const std::string& needle) {
    const auto pos = src.find(needle);
    if (pos == std::string::npos) return -1;
    int line = 1;
    for (std::size_t i = 0; i < pos; ++i)
        if (src[i] == '\n') ++line;
    return line;
}

// The driver's captured stderr is ONE blob, so the LINE a diagnostic was
// reported at is read out of that text: is there a diagnostic ON LINE `line`
// whose text contains `needle`?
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

// The refusal every row below expects at the `Sum()` call.
void expectSumRefusedAtCall(const JitResult& r, const std::string& src,
                            const char* elemName) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    const int line = lineOf(src, "Sum()");
    BEZEL_EXPECT_TRUE(line > 0);
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, line,
        "Sum() requires the element type to satisfy `T: INumber<T>` "
        "(stdlib §5.1 / spec §2.19 / #4730)"));
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, line, (std::string("`") + elemName + "` does not conform to `INumber<" +
                  elemName + ">`.")
                     .c_str()));
    // The compile must END in the located diagnostic, not in a codegen abort.
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("IR verification failed") ==
                      std::string::npos);
}

}  // namespace

// ── Row 1: THE ISSUE'S REPRO, VERBATIM ─────────────────────────────────────
// A user class implementing `IEnumerable<Item>`, read through an
// `IEnumerable<Item>` local — the vtable-backed receiver.
//
// RED WITHOUT THE FIX: the compile ABORTED with "Both operands to a binary
// operator are not of the same type!" / "IR verification failed".
BEZEL_TEST(sema_sum_non_inumber_element_9561,
           the_issues_own_repro_is_rejected_spec_14_2) {
    const std::string src = std::string(kItem) + kUserSource +
                            "public class Program\n"
                            "  public static method Main()\n"
                            "    var s: IEnumerable<Item> := new ISource();\n"
                            "    Console.WriteLine(s.Sum());\n"
                            "  end Main;\n"
                            "end Program;\n";
    auto r = runAot(src);
    expectSumRefusedAtCall(r, src, "Item");
}

// ── Row 2: an `IEnumerable<Item>` LOCAL bound to an `Array<Item>` ──────────
// The same vtable-backed receiver family reached from a concrete collection.
//
// RED WITHOUT THE FIX: the same IR verification failure.
BEZEL_TEST(sema_sum_non_inumber_element_9561,
           an_ienumerable_local_over_an_array_is_rejected_spec_14_2) {
    const std::string src = std::string(kItem) +
                            "public class Program\n"
                            "  public static method Main()\n"
                            "    var a := new Array<Item>();\n"
                            "    using var t := new Item(1); a.Add(t);\n"
                            "    var s: IEnumerable<Item> := a;\n"
                            "    Console.WriteLine(s.Sum());\n"
                            "  end Main;\n"
                            "end Program;\n";
    auto r = runAot(src);
    expectSumRefusedAtCall(r, src, "Item");
}

// ── Row 3: the LAZY receiver (a LINQ result) ───────────────────────────────
// `Where(...)` returns a lazy `IEnumerable<T>`; the terminal `Sum()` runs on
// THAT receiver — a different family from the concrete `Array<T>`.
//
// RED WITHOUT THE FIX: the same IR verification failure.
BEZEL_TEST(sema_sum_non_inumber_element_9561,
           the_lazy_receiver_is_rejected_spec_14_2) {
    const std::string src =
        std::string(kItem) +
        "public class Program\n"
        "  public static method Main()\n"
        "    var a := new Array<Item>();\n"
        "    using var t := new Item(1); a.Add(t);\n"
        "    Console.WriteLine(a.Where(lambda(x) => x.v > 0).Sum());\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAot(src);
    expectSumRefusedAtCall(r, src, "Item");
}

// ── Row 4: a USER `IEnumerable<Item>` class as the receiver itself ─────────
// No `IEnumerable<Item>` annotation: the receiver is the user class.
//
// RED WITHOUT THE FIX: the same IR verification failure.
BEZEL_TEST(sema_sum_non_inumber_element_9561,
           a_user_enumerable_class_receiver_is_rejected_spec_14_2) {
    const std::string src = std::string(kItem) + kUserSource +
                            "public class Program\n"
                            "  public static method Main()\n"
                            "    var s := new ISource();\n"
                            "    Console.WriteLine(s.Sum());\n"
                            "  end Main;\n"
                            "end Program;\n";
    auto r = runAot(src);
    expectSumRefusedAtCall(r, src, "Item");
}

// ── Row 5: the NULLABLE-primitive element through the lazy receiver ────────
// spec §14.2: a nullable `T?` does not satisfy `T: INumber<T>`. The concrete
// arm refused `Array<int?>.Sum()` (#4730); the lazy twin did not.
//
// RED WITHOUT THE FIX: see the matrix in the commit message.
BEZEL_TEST(sema_sum_non_inumber_element_9561,
           a_nullable_primitive_element_through_the_lazy_receiver_is_rejected) {
    const std::string src =
        "module Conf;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var a := new Array<int?>(); a.Add(1); a.Add(null);\n"
        "    var s: IEnumerable<int?> := a;\n"
        "    Console.WriteLine(s.Sum());\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(reportsAtLine(
        r, lineOf(src, "Sum()"),
        "Sum() requires the element type to satisfy `T: INumber<T>` "
        "(stdlib §5.1 / spec §2.19 / #4730); `int?` does not conform"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("IR verification failed") ==
                      std::string::npos);
}

// ── Row 6: the named boundary control (lane contract §7) ───────────────────
// What the fix must NOT refuse: the INumber conformers `int`, `double` and
// `decimal` through the vtable-backed and the lazy receivers, and the SELECTOR
// form `Sum(x => x.v)` over the SAME non-INumber `Item` element (the bound
// falls on the selector's result `U = int`, not on `T`). GREEN on the base (it
// has always worked); it goes RED under a plausible wrong fix that refuses
// every non-INumber element in every form, or every `IEnumerable<T>` Sum. It
// loops 200 times under the CHECKED AOT path (AddressSanitizer plus
// LeakSanitizer), because the `Item` allocated per iteration is 200 heap
// blocks.
BEZEL_TEST(sema_sum_non_inumber_element_9561,
           the_inumber_and_selector_forms_are_still_admitted_spec_5_1) {
    auto r = runAotChecked(
        std::string(kItem) +
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var a := new Array<Item>();\n"
        "      using var t := new Item(4); a.Add(t);\n"
        "      var e: IEnumerable<Item> := a;\n"
        "      total := total + e.Sum(lambda(x) => x.v);\n"
        "      total := total + a.Where(lambda(x) => true).Sum(lambda(x) => x.v);\n"
        "    end for;\n"
        "    var n := new Array<int>(); n.Add(1); n.Add(2);\n"
        "    var d := new Array<double>(); d.Add(1.5);\n"
        "    var m := new Array<decimal>(); m.Add(2.5m);\n"
        "    var en: IEnumerable<int> := n;\n"
        "    var ed: IEnumerable<double> := d;\n"
        "    var em: IEnumerable<decimal> := m;\n"
        "    Console.WriteLine(total);\n"
        "    Console.WriteLine(en.Sum());\n"
        "    Console.WriteLine(ed.Sum());\n"
        "    Console.WriteLine(em.Sum());\n"
        "    Console.WriteLine(n.Where(lambda(x) => x > 0).Sum());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 200 iterations of 4 + 4 = 1600; then 3, 1.5, 2.5, 3.
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1600\n3\n1.5\n2.5\n3\n"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: LeakSanitizer") ==
                      std::string::npos);
}
