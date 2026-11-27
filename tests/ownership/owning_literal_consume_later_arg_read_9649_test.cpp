// Spec-derived regression tests for issue #9649: a LATER argument of the same
// call that reads a binding an EARLIER argument's owning-collection literal
// consumed is a read-after-consume error at the INITIALIZER and ASSIGNMENT-RHS
// positions, exactly as it already is at the bare-statement / return-operand
// position.
//
//   var r := Two2([p], p.v);            // call, initializer
//   var h := new Holder2([p], p.v);     // constructor, initializer
//   r := Two2([p], p.v);                // call, assignment RHS
//   h := new Holder2([p], p.v);         // constructor, assignment RHS
//
// THE DEFECT (MEASURED on r30-c1 @ f8134430f, `bezelc --sanitize=address`):
// all four compiled and aborted at run time with an AddressSanitizer SEGV on
// the zero page. `handleLocalDecl` / `handleAssignment` read-check the WHOLE
// initializer before `recordMovesIn` records the literal's consume (#9579,
// #9623), so `p.v` was read-checked while `p` was still Owned; codegen then
// nulled `p`'s slot at the literal's materialization and `p.v` read through
// the null slot.
//
// THE SPEC (v0.360):
//
//   §28.3, the consume table, row K3.1: "store into an `owned` field or
//   owning-collection slot ... | none - the declared slot announces
//   (marker-free) | moved-from - a later read is an error until reassigned".
//
//   §15.4: "For owning targets, the literal's element expressions must
//   produce owned values; ownership transfers from each expression into the
//   constructed collection." The literal is context-typed by the parameter
//   it is passed to, so `[p]` at an `owned OwningArray<Pt>` formal consumes
//   `p`.
//
//   §22.5: the arguments are evaluated left to right, so `p.v` in a LATER
//   argument is read AFTER the consume; an EARLIER argument (`Two2b(p.v,
//   [p])`) is read before it and stays legal.
//
// ORACLE: `runAotChecked` (fork-isolated compile + link + native exec, with
// the generated-code ASan/LSan leg). The reject rows pin the diagnostic text
// AND its real `line:column` (the later read of `p`); the two controls repeat
// the legal earlier-argument read 200 times under the sanitizer.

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

// Compiled, ran under the sanitizer leg, exited 0, printed exactly `out`.
void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) text += d.message + "\n";
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// ROW 1 — the issue's x01 repro: a METHOD CALL in a local declaration's
// initializer (`recordMovesInArgs`).
// RED on the base: accepted, then an ASan SEGV at run time.
BEZEL_TEST(ownership_owning_literal_consume_later_arg_read_9649,
           call_initializer_later_arg_reads_consumed_local_is_rejected_spec_28_3) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    var r := Two2([p], p.v);\n"
        "    Console.WriteLine(r); return 0;\n");
    expectRejectedAtLaterRead(runAotChecked(src), src, "[p], p.v", 5);
}

// ROW 2 — the issue's c08 repro: a CONSTRUCTOR in a local declaration's
// initializer (`recordMovesIn`'s NewExpr arm).
// RED on the base: accepted, then an ASan SEGV at run time.
BEZEL_TEST(ownership_owning_literal_consume_later_arg_read_9649,
           ctor_initializer_later_arg_reads_consumed_local_is_rejected_spec_28_3) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    var h := new Holder2([p], p.v);\n"
        "    Console.WriteLine(h.tag); return 0;\n");
    expectRejectedAtLaterRead(runAotChecked(src), src, "[p], p.v", 5);
}

// ROW 3 — a METHOD CALL on an assignment's right-hand side
// (`handleAssignment`).
// RED on the base: accepted, then an ASan SEGV at run time.
BEZEL_TEST(ownership_owning_literal_consume_later_arg_read_9649,
           call_assignment_later_arg_reads_consumed_local_is_rejected_spec_28_3) {
    const std::string src = program(
        "    var p := new Pt(8); var r := 0;\n"
        "    r := Two2([p], p.v);\n"
        "    Console.WriteLine(r); return 0;\n");
    expectRejectedAtLaterRead(runAotChecked(src), src, "[p], p.v", 5);
}

// ROW 4 — the issue's x02 repro: a CONSTRUCTOR on an assignment's right-hand
// side.
// RED on the base: accepted, then an ASan SEGV at run time.
BEZEL_TEST(ownership_owning_literal_consume_later_arg_read_9649,
           ctor_assignment_later_arg_reads_consumed_local_is_rejected_spec_28_3) {
    const std::string src = program(
        "    var p := new Pt(8); var h := new Holder2([], 0);\n"
        "    h := new Holder2([p], p.v);\n"
        "    Console.WriteLine(h.tag); return 0;\n");
    expectRejectedAtLaterRead(runAotChecked(src), src, "[p], p.v", 5);
}

// ROW 5 — the read is NESTED in a larger expression of the later argument
// (`p.v + 1`) and the call is nested in the initializer (`1 + Two2(...)`).
// RED on the base: accepted, then an ASan SEGV at run time.
BEZEL_TEST(ownership_owning_literal_consume_later_arg_read_9649,
           nested_read_in_later_arg_expression_is_rejected_spec_28_3) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    var r := 1 + Two2([p], 2 * p.v + 1);\n"
        "    Console.WriteLine(r); return 0;\n");
    expectRejectedAtLaterRead(runAotChecked(src), src, "[p], 2 * p.v", 9);
}

// CONTROL A — the earlier-argument twin of the call form: `Two2b(p.v, [p])`
// reads `p` BEFORE the consume (§22.5), and stays accepted; 200x under ASan.
// Red under a plausible wrong fix: rejecting EVERY read of `p` anywhere in
// the argument list.
BEZEL_TEST(ownership_owning_literal_consume_later_arg_read_9649,
           control_call_earlier_arg_read_stays_accepted_spec_22_5) {
    const std::string src = program(
        "    var i := 0; var acc := 0;\n"
        "    while i < 200 do\n"
        "      var p := new Pt(3);\n"
        "      var r := Two2b(p.v, [p]);\n"
        "      acc := acc + r; i := i + 1;\n"
        "    end while;\n"
        "    Console.WriteLine(acc); return 0;\n");
    expectClean(runAotChecked(src), "800\n");
}

// CONTROL B — the earlier-argument twin of the constructor form, in the
// assignment position: `new Holder2(p.v, ...)` is not possible with this
// ctor's shape, so the earlier read is a NAMED, reordered argument
// (`new Holder2(tag := p.v, xs := [p])`, §22.5: arguments evaluate in source
// order). 200x under ASan. Red under the same wrong fix as control A.
BEZEL_TEST(ownership_owning_literal_consume_later_arg_read_9649,
           control_ctor_named_earlier_arg_read_stays_accepted_spec_22_5) {
    const std::string src = program(
        "    var i := 0; var acc := 0; var h := new Holder2([], 0);\n"
        "    while i < 200 do\n"
        "      var p := new Pt(3);\n"
        "      h := new Holder2(tag := p.v, xs := [p]);\n"
        "      acc := acc + h.tag + h.items[0].v; i := i + 1;\n"
        "    end while;\n"
        "    Console.WriteLine(acc); return 0;\n");
    expectClean(runAotChecked(src), "1200\n");
}
