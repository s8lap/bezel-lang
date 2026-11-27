// Spec-derived regression tests for issue #9669: three residual spellings of
// #9649's defect. A LATER argument of the same call that reads a binding an
// EARLIER argument's owning-collection literal consumed is a read-after-consume
// error (§28.3's consume table, row K3.1, "moved-from - a later read is an
// error until reassigned"; §22.5, arguments evaluate left to right; §15.4,
// "ownership transfers from each expression into the constructed collection";
// §22.3, `move` is an explicit consume; all v0.360).
//
//   Fn([p], lambda() => p.v);            // bare statement, lambda capture read
//   var r := Two2([move p], p.v);        // `move p` element is a consume
//   var r := TwoW(Wrap([p]), p.v);       // literal inside a nested call
//
// THE DEFECT (MEASURED on r30-c1 @ 8c6714a99): all three compiled; the first
// and the third abort at run time with an AddressSanitizer SEGV on the null
// slot codegen leaves at the consumed binding. #9649's
// `reportLaterArgReadsOfLiteralConsumed` was not reached from the
// bare-statement path, read only an unmarked identifier element, and only a
// literal that IS an argument.
//
// ORACLE: `runAotChecked`. Each reject row pins the diagnostic text AND the
// real `line:column` of the later read of `p`. The spec-decided accepted twins
// (a different binding, a borrowing formal, an empty literal, a named earlier
// argument, a lambda that does not mention `p`, a nested call whose formal
// borrows) live in the conformance corpus candidates, not here.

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


// ROW 1 — the bare-statement call with a LAMBDA argument that captures and
// reads `p` after the literal consumed it.
// RED on the base: accepted, then an ASan SEGV at run time.
BEZEL_TEST(ownership_owning_literal_consume_later_arg_read_9669,
           bare_statement_lambda_arg_reads_consumed_local_is_rejected_spec_28_3) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    Fn([p], lambda() => p.v);\n"
        "    return 0;\n");
    expectRejectedAtLaterRead(runAotChecked(src), src, "lambda() => p.v", 12);
}

// ROW 2 — `[move p]` is an explicit consume (§22.3) of `p`; the later read is
// the error.
// RED on the base: accepted.
BEZEL_TEST(ownership_owning_literal_consume_later_arg_read_9669,
           move_marked_literal_element_consumes_for_later_arg_spec_22_3) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    var r := Two2([move p], p.v);\n"
        "    Console.WriteLine(r); return 0;\n");
    expectRejectedAtLaterRead(runAotChecked(src), src, "[move p], p.v", 10);
}

// ROW 3 — the literal is inside the FIRST argument's inner call; the second
// argument reads `p` afterwards (§22.5 textual order).
// RED on the base: accepted, then an ASan SEGV at run time.
BEZEL_TEST(ownership_owning_literal_consume_later_arg_read_9669,
           literal_in_nested_call_consumes_for_later_arg_spec_22_5) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    var r := TwoW(Wrap([p]), p.v);\n"
        "    Console.WriteLine(r); return 0;\n");
    expectRejectedAtLaterRead(runAotChecked(src), src, "Wrap([p]), p.v", 11);
}

// ROW 4 — the `[move p]` spelling at the bare-statement position.
// RED on the base: accepted.
BEZEL_TEST(ownership_owning_literal_consume_later_arg_read_9669,
           bare_statement_move_marked_element_later_arg_spec_22_3) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    _ := Two2([move p], p.v);\n"
        "    return 0;\n");
    expectRejectedAtLaterRead(runAotChecked(src), src, "[move p], p.v", 10);
}
