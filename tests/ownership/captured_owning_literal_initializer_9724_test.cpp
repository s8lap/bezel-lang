// Spec-derived regression tests for issue #9724: inside a closure body, a
// CAPTURED owned binding `p` used as an UNMARKED element of an owning-family
// literal in a local initializer or assignment (§28.3 *Captured owned
// bindings*, §28.3's consume table row K3.1, §15.4, v0.360). Twin of #9715
// (call / constructor arguments) at the initializer / assignment position:
//
//   var f := lambda() => do var xs: OwningArray<Pt> := [p]; ... end;
//
// ORACLE: `runAotChecked`. Reject rows pin the existing diagnostic and the
// real `line:column` of the captured `p`. Two named controls run 200x.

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



BEZEL_TEST(ownership_captured_owning_literal_initializer_9724, issue_repro_local_initializer_is_rejected_spec_28_3_k3_1) {
    const std::string src = program(
        "    var p := new Pt(2);\n"
        "    var f := lambda() => do\n"
        "      var xs: OwningArray<Pt> := [p];\n"
        "      using var h := move xs;\n"
        "      return h.Count;\n"
        "    end;\n"
        "    return f() - 1;\n");
    expectTransferRejected(runAotChecked(src), src, "p", "[p];", 1);
}

BEZEL_TEST(ownership_captured_owning_literal_initializer_9724, const_initializer_is_rejected_spec_28_3_k3_1) {
    const std::string src = program(
        "    var p := new Pt(2);\n"
        "    var f := lambda() => do\n"
        "      const xs: OwningArray<Pt> := [p];\n"
        "      return xs.Count;\n"
        "    end;\n"
        "    return f() - 1;\n");
    expectTransferRejected(runAotChecked(src), src, "p", "[p];", 1);
}

BEZEL_TEST(ownership_captured_owning_literal_initializer_9724, assignment_rhs_is_rejected_spec_28_3_k3_1) {
    const std::string src = program(
        "    var p := new Pt(2);\n"
        "    var f := lambda() => do\n"
        "      var xs: OwningArray<Pt> := [new Pt(1)];\n"
        "      xs := [p];\n"
        "      using var h := move xs;\n"
        "      return h.Count;\n"
        "    end;\n"
        "    return f() - 1;\n");
    expectTransferRejected(runAotChecked(src), src, "p", "xs := [p];", 7);
}

BEZEL_TEST(ownership_captured_owning_literal_initializer_9724, nested_literal_initializer_is_rejected_spec_15_4) {
    const std::string src = program(
        "    var p := new Pt(2);\n"
        "    var f := lambda() => do\n"
        "      var xs: OwningArray<OwningArray<Pt>> := [[p]];\n"
        "      using var h := move xs;\n"
        "      return h.Count;\n"
        "    end;\n"
        "    return f() - 1;\n");
    expectTransferRejected(runAotChecked(src), src, "p", "[[p]];", 2);
}

BEZEL_TEST(ownership_captured_owning_literal_initializer_9724, dictionary_value_initializer_is_rejected_spec_28_3_k3_1) {
    const std::string src = program(
        "    var p := new Pt(2);\n"
        "    var f := lambda() => do\n"
        "      var xs: OwningDictionary<string, Pt> := [\"a\": p];\n"
        "      using var h := move xs;\n"
        "      return h.Count;\n"
        "    end;\n"
        "    return f() - 1;\n");
    expectTransferRejected(runAotChecked(src), src, "p", "[\"a\": p];", 6);
}

// CONTROL 1 (green on base AND fix): a closure-LOCAL owned binding into a
// local owning literal is the closure's own value. 200 iterations, printed.
BEZEL_TEST(ownership_captured_owning_literal_initializer_9724, closure_local_owned_element_is_accepted_200x_spec_28_3) {
    const std::string src = program(
        "    var s := 0;\n"
        "    var f := lambda() => do\n"
        "      var q := new Pt(1);\n"
        "      var xs: OwningArray<Pt> := [q];\n"
        "      using var h := move xs;\n"
        "      return h.Count;\n"
        "    end;\n"
        "    for var i in 0..<200 do\n"
        "      s := s + f();\n"
        "    end;\n"
        "    Console.WriteLine(s);\n"
        "    return 0;\n");
    const JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
}

// CONTROL 2 (green on base AND fix): a BORROWING `Array` literal local
// initializer borrows the captured binding. 200 iterations, printed.
BEZEL_TEST(ownership_captured_owning_literal_initializer_9724, borrowing_array_initializer_is_accepted_200x_spec_15_4) {
    const std::string src = program(
        "    var s := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var p := new Pt(i);\n"
        "      var f := lambda() => do\n"
        "        var xs: Array<Pt> := [p];\n"
        "        return xs.Count;\n"
        "      end;\n"
        "      s := s + f();\n"
        "    end;\n"
        "    Console.WriteLine(s);\n"
        "    return 0;\n");
    const JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
}
