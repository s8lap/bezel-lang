// Spec-derived regression tests for issue #9715: a closure BODY that passes a
// CAPTURED owned binding `p` as an UNMARKED element of an owning-family
// literal argument (§28.3 *Captured owned bindings*, §28.3's consume table
// row K3.1, §15.4, v0.360).
//
//   var p := new Pt(8);
//   var f := lambda() => FnB(lambda() => 1, [p]);   // FnB(.., xs: owned OwningArray<Pt>)
//
// §28.3 K3.1: the owning-collection slot announces the transfer marker-free,
// so `[p]` consumes `p`. §28.3 *Captured owned bindings*: a closure consume
// of a captured owned binding is a compile error whether or not the closure
// escapes ("cannot transfer captured owned binding"). The marked and
// owned-sink spellings were already rejected; the unmarked literal element was
// accepted and the enclosing scope's disposal freed `p` a second time (ASan
// heap-use-after-free).
//
// ORACLE: `runAotChecked`. Reject rows pin the existing diagnostic AND the
// real `line:column` of the captured `p`. Two named controls (borrowing
// literal in a closure; fresh `new Pt` element) run 200 iterations.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <iostream>
#include <string>

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

constexpr const char* kPrelude =
    "module M; import System; "
    "class Pt "
    "  public v: int; "
    "  public constructor(v: int) this.v := v; end constructor; "
    "end Pt; "
    "class Holder3 "
    "  public owned items: OwningArray<Pt>; "
    "  public n: int; "
    "  public constructor(f: () -> int, xs: owned OwningArray<Pt>) "
    "    this.items := xs; this.n := f(); "
    "  end constructor; "
    "end Holder3; "
    "public class Program "
    "  public static method FnB(f: () -> int, xs: owned OwningArray<Pt>): int "
    "    using var hold := move xs; return hold.Count + f(); "
    "  end FnB; "
    "  public static method FnA(xs: owned OwningArray<Pt>, f: () -> int): int "
    "    using var hold := move xs; return hold.Count + f(); "
    "  end FnA; "
    "  public static method FnN(f: () -> int, "
    "                           xs: owned OwningArray<OwningArray<Pt>>): int "
    "    using var hold := move xs; return hold.Count + f(); "
    "  end FnN; "
    "  public static method FnD(f: () -> int, "
    "                           xs: owned OwningDictionary<string, Pt>): int "
    "    using var hold := move xs; return hold.Count + f(); "
    "  end FnD; "
    "  public static method FnS(f: () -> int, xs: Array<Pt>): int "
    "    return xs.Count + f(); "
    "  end FnS; "
    "  public static method Wrap(xs: owned OwningArray<Pt>): owned OwningArray<Pt> "
    "    return xs; "
    "  end Wrap; "
    "  public static method Main(): int\n";

std::string program(const std::string& bodyLines) {
    return std::string(kPrelude) + bodyLines + "  end Main;\nend Program;\n";
}

std::string lineCol(const std::string& src, std::size_t offset) {
    std::size_t line = 1, last = std::string::npos;
    for (std::size_t i = 0; i < offset; ++i)
        if (src[i] == '\n') { ++line; last = i; }
    const std::size_t col = (last == std::string::npos) ? offset + 1 : offset - last;
    return std::to_string(line) + ":" + std::to_string(col);
}

// Rejected at compile time with the closure-transfer error on `p`, located at
// the captured element: `markerOffset` is the byte of `p` inside `marker`.
void expectTransferRejected(const JitResult& r, const std::string& src,
                            const char* name, const char* marker,
                            std::size_t markerOffset) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    const std::size_t at = src.find(marker);
    BEZEL_EXPECT_TRUE(at != std::string::npos);
    const std::string needle =
        ":" + lineCol(src, at + markerOffset) + ": cannot transfer captured owned binding `" +
        std::string(name) + "` inside a closure";
    bool found = false;
    std::string all;
    for (const auto& d : r.diagnostics.diagnostics()) {
        all += d.message;
        if (d.message.find(needle) != std::string::npos) found = true;
    }
    if (!found)
        std::cout << "    [ EXPECTED ] " << needle << "\n    [ GOT ] " << all << "\n";
    BEZEL_EXPECT_TRUE(found);
}

}  // namespace


BEZEL_TEST(ownership_captured_owning_literal_element_9715, issue_repro_closure_body_unmarked_literal_element_is_rejected_spec_28_3_k3_1) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    var f := lambda() => FnB(lambda() => 1, [p]);\n"
        "    Console.WriteLine(f());\n"
        "    return 0;\n");
    expectTransferRejected(runAotChecked(src), src, "p", "[p]);", 1);
}

BEZEL_TEST(ownership_captured_owning_literal_element_9715, two_elements_both_captured_are_rejected_spec_28_3_k3_1) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    var q := new Pt(9);\n"
        "    var f := lambda() => FnB(lambda() => 1, [p, q]);\n"
        "    Console.WriteLine(f());\n"
        "    return 0;\n");
    const JitResult r = runAotChecked(src);
    expectTransferRejected(r, src, "p", "[p, q]", 1);
    expectTransferRejected(r, src, "q", "[p, q]", 4);
}

BEZEL_TEST(ownership_captured_owning_literal_element_9715, nested_literal_element_is_rejected_spec_15_4) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    var f := lambda() => FnN(lambda() => 1, [[p]]);\n"
        "    Console.WriteLine(f());\n"
        "    return 0;\n");
    expectTransferRejected(runAotChecked(src), src, "p", "[[p]]", 2);
}

BEZEL_TEST(ownership_captured_owning_literal_element_9715, dictionary_value_is_rejected_spec_28_3_k3_1) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    var f := lambda() => FnD(lambda() => 1, [\"a\": p]);\n"
        "    Console.WriteLine(f());\n"
        "    return 0;\n");
    expectTransferRejected(runAotChecked(src), src, "p", "[\"a\": p]", 6);
}

BEZEL_TEST(ownership_captured_owning_literal_element_9715, constructor_argument_is_rejected_spec_28_3_k3_1) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    var f := lambda() => new Holder3(lambda() => 1, [p]).n;\n"
        "    Console.WriteLine(f());\n"
        "    return 0;\n");
    expectTransferRejected(runAotChecked(src), src, "p", "[p]).n", 1);
}

BEZEL_TEST(ownership_captured_owning_literal_element_9715, nested_lambda_body_is_rejected_spec_28_3_k3_1) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    var f := lambda() => (lambda() => FnB(lambda() => 1, [p]))();\n"
        "    Console.WriteLine(f());\n"
        "    return 0;\n");
    expectTransferRejected(runAotChecked(src), src, "p", "[p]))();", 1);
}

// CONTROL 1 (green on base AND fix): a borrowing-family literal in a closure
// borrows the captured binding. 200 iterations, printed.
BEZEL_TEST(ownership_captured_owning_literal_element_9715, borrowing_literal_in_closure_is_accepted_200x_spec_15_4) {
    const std::string src = program(
        "    var s := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var p := new Pt(i);\n"
        "      var f := lambda() => FnS(lambda() => 1, [p]);\n"
        "      s := s + f();\n"
        "    end;\n"
        "    Console.WriteLine(s);\n"
        "    return 0;\n");
    const JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("400\n"));
}

// CONTROL 2 (green on base AND fix): a fresh `new Pt` element inside the
// closure is a producer, not the captured binding. 200 iterations, printed.
BEZEL_TEST(ownership_captured_owning_literal_element_9715, fresh_element_in_closure_is_accepted_200x_spec_28_3) {
    const std::string src = program(
        "    var s := 0;\n"
        "    var k := 3;\n"
        "    var f := lambda() => FnB(lambda() => k, [new Pt(1)]);\n"
        "    for var i in 0..<200 do\n"
        "      s := s + f();\n"
        "    end;\n"
        "    Console.WriteLine(s);\n"
        "    return 0;\n");
    const JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("800\n"));
}
