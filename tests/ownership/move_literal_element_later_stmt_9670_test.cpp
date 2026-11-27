// Spec-derived regression tests for issue #9670: a `[move p]` element of a
// collection-literal argument in a BARE-STATEMENT call consumes `p`
// (§22.3: `move` is an explicit consume wherever it is written), and §28.3's
// consume table, row K3.1, gives the consumed binding the post-state
// "moved-from - a later read is an error until reassigned" (v0.360).
//
//   Two2([move p], 3);            // bare expression statement
//   Console.WriteLine(p.v);       // the later STATEMENT's read is the error
//
// THE DEFECT (MEASURED on r30-c1 @ e88e34c90): the bare-statement path
// (`handleDischarge`) only read-checked a literal argument, so the `move`
// element never reached the moved-from state; the program compiled and the
// later read dereferenced the null slot codegen leaves at the consumed
// binding (ASan SEGV). The initializer twin `var r := Two2([move p], 3);` was
// already rejected, because `recordMovesInArgs` records the literal's moves.
// The fix reuses that same walk (`recordMovesIn` on a literal argument).
//
// ORACLE: `runAotChecked`. Each reject row pins the diagnostic text AND the
// real `line:column` of the later read of `p`. The reassignment boundary is a
// 200-iteration runtime row that prints a value. The other spec-decided
// twins (a different binding, a `var` initializer, an outer-loop consume) live
// in the conformance corpus candidates, not here.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <iostream>
#include <string>

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// All on line 1 so the program body's own lines are countable.
constexpr const char* kPrelude =
    "module M; import System; "
    "class Pt "
    "  public v: int; "
    "  public constructor(v: int) this.v := v; end constructor; "
    "end Pt; "
    "class Holder2 "
    "  public owned items: OwningArray<Pt>; "
    "  public tag: int; "
    "  public constructor(xs: owned OwningArray<Pt>, tag: int) "
    "    this.items := xs; this.tag := tag; "
    "  end constructor; "
    "end Holder2; "
    "public class Program "
    "  public static method Two2(xs: owned OwningArray<Pt>, v: int): int "
    "    using var hold := move xs; return hold.Count + v; "
    "  end Two2; "
    "  public static method Two2b(v: int, xs: owned OwningArray<Pt>): int "
    "    using var hold := move xs; return hold.Count + v; "
    "  end Two2b; "
    "  public static method Fn(xs: owned OwningArray<Pt>, f: () -> int): int "
    "    using var hold := move xs; return hold.Count + f(); "
    "  end Fn; "
    "  public static method Wrap(xs: owned OwningArray<Pt>): owned OwningArray<Pt> "
    "    return xs; "
    "  end Wrap; "
    "  public static method TwoW(xs: owned OwningArray<Pt>, v: int): int "
    "    using var hold := move xs; return hold.Count + v; "
    "  end TwoW; "
    "  public static method Hold(h: owned Holder2): int "
    "    using var x := move h; return x.tag; "
    "  end Hold; "
    "  public static method PtId(q: owned Pt): owned Pt "
    "    return q; "
    "  end PtId; "
    "  public static method Main(): int\n";

std::string program(const std::string& bodyLines) {
    return std::string(kPrelude) + bodyLines +
           "  end Main;\n"
           "end Program;\n";
}

// 1-based `line:column` of byte `offset` in `src`.
std::string lineCol(const std::string& src, std::size_t offset) {
    std::size_t line = 1, last = std::string::npos;
    for (std::size_t i = 0; i < offset; ++i)
        if (src[i] == '\n') { ++line; last = i; }
    const std::size_t col = (last == std::string::npos) ? offset + 1 : offset - last;
    return std::to_string(line) + ":" + std::to_string(col);
}

// Rejected at compile time with the read-after-consume error on `p`, located
// at the LATER read: `marker` is a unique substring of `src` whose byte
// `markerOffset` is the `p` that is read.
void expectRejectedAtLaterRead(const JitResult& r, const std::string& src,
                               const char* marker, std::size_t markerOffset) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    const std::size_t at = src.find(marker);
    BEZEL_EXPECT_TRUE(at != std::string::npos);
    const std::string needle =
        ":" + lineCol(src, at + markerOffset) +
        ": owned value in `p` was already moved out at this point (§28.3)";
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


// ROW 1 — the issue's repro: a `[move p]` element in a bare-statement call,
// then a later statement reads `p`.
// RED on the base: accepted, then an ASan SEGV at run time.
BEZEL_TEST(ownership_move_literal_element_later_stmt_9670,
           bare_statement_move_element_then_read_is_rejected_spec_28_3_k3_1) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    Two2([move p], 3);\n"
        "    Console.WriteLine(p.v);\n"
        "    return 0;\n");
    expectRejectedAtLaterRead(runAotChecked(src), src, "WriteLine(p.v)", 10);
}

// ROW 2 — the same consume through the `_ :=` discard spelling of a call
// statement.
// RED on the base: accepted.
BEZEL_TEST(ownership_move_literal_element_later_stmt_9670,
           discard_statement_move_element_then_read_is_rejected_spec_22_3) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    _ := Two2([move p], 3);\n"
        "    Console.WriteLine(p.v);\n"
        "    return 0;\n");
    expectRejectedAtLaterRead(runAotChecked(src), src, "WriteLine(p.v)", 10);
}

// ROW 3 — the literal is an argument of a `new` that is itself an argument of
// the bare-statement call (the constructor arm of the same walk).
// RED on the base: accepted, then an ASan SEGV at run time.
BEZEL_TEST(ownership_move_literal_element_later_stmt_9670,
           new_in_bare_statement_call_move_element_then_read_is_rejected_spec_22_3) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    Hold(new Holder2([move p], 3));\n"
        "    Console.WriteLine(p.v);\n"
        "    return 0;\n");
    expectRejectedAtLaterRead(runAotChecked(src), src, "WriteLine(p.v)", 10);
}

// ROW 4 — the literal is inside an inner call's argument.
// RED on the base: accepted, then an ASan SEGV at run time.
BEZEL_TEST(ownership_move_literal_element_later_stmt_9670,
           nested_call_move_element_then_read_is_rejected_spec_22_3) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    TwoW(Wrap([move p]), 3);\n"
        "    Console.WriteLine(p.v);\n"
        "    return 0;\n");
    expectRejectedAtLaterRead(runAotChecked(src), src, "WriteLine(p.v)", 10);
}

// ROW 5 — the `move p` is an argument of a call that is an ELEMENT of the
// literal argument.
// RED on the base: accepted, then an ASan SEGV at run time.
BEZEL_TEST(ownership_move_literal_element_later_stmt_9670,
           move_argument_of_call_inside_literal_element_then_read_is_rejected_spec_22_3) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    Two2([PtId(move p)], 3);\n"
        "    Console.WriteLine(p.v);\n"
        "    return 0;\n");
    expectRejectedAtLaterRead(runAotChecked(src), src, "WriteLine(p.v)", 10);
}

// BOUNDARY CONTROL (green on the base AND with the fix, named in the commit
// body): "a later read is an error UNTIL REASSIGNED" (§28.3 K3.1). 200
// iterations, each moving `p` into a bare-statement call and reassigning it;
// the value read at the end proves the reassigned binding is live and that
// nothing was freed twice. A fix that left `p` moved-from after the
// reassignment would reject this program.
BEZEL_TEST(ownership_move_literal_element_later_stmt_9670,
           reassigned_after_move_element_is_readable_200x_spec_28_3_k3_1) {
    const std::string src = program(
        "    var p := new Pt(0);\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      Two2([move p], i);\n"
        "      p := new Pt(i);\n"
        "      i := i + 1;\n"
        "    end while;\n"
        "    Console.WriteLine(p.v);\n"
        "    return 0;\n");
    const JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("199\n"));
}
