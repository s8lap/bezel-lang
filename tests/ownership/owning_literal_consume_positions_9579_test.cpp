// Spec-derived regression tests for issue #9579: an owning-collection
// LITERAL's element slot must CONSUME an unmarked named owned local at EVERY
// position the literal is written in — not only at the local declaration.
//
// #9460 (picked to staging as 3ba0e7300 + 61e087077) implemented the consume
// at the LOCAL-DECLARATION position only (`var arr := [p]`), through
// `MethodOwnership::recordOwningLiteralElementConsumes` in
// src/ownership/Ownership.cpp. The other positions were left unconsumed, so
// the element sat in an owned slot as a BORROW: the collection's cascade
// disposed it, and the binding's own scope-end free disposed it again — a
// double free.
//
// THE DEFECT (MEASURED on r30-c1 @ 61e087077, `scripts/agent_check.sh --probe
// --asan`):
//
//   var p := new Pt(1);
//   acc := acc + Take([p]);        // the CALL-ARGUMENT position
//
//   public static method Build(): owned OwningArray<Pt>
//     var p := new Pt(1); return [p];   // the RETURN position
//   end Build;
//
// COMPILE and are heap-use-after-frees under ASan —
// "ERROR: AddressSanitizer: heap-use-after-free … bz$elemDispose bezel": the
// collection's cascade disposes the element `p`, and `p`'s own scope-end
// free disposes it again.
//
// THE SPEC (v0.360) — the element position IS a consuming sink, and it is
// the same sink at every position:
//
//   §28.3.4, the producers table, the owned-local-read row: "Local-variable
//   read `x` where `x` is owned … **Classified by the position the read
//   appears in** … In an **owned-consuming position**, the read transfers
//   ownership out of `x` and `x` takes the consume table's post-state".
//
//   §28.3, the consume table, row K3.1: "store into an `owned` field or
//   **owning-collection slot**, including through a `set(owned)` accessor |
//   none — the declared slot announces (**marker-free**) | **moved-from** —
//   a later read is an error until reassigned".
//
//   §15.4: "For owning targets, the literal's element expressions **must
//   produce owned values**; **ownership transfers from each expression into
//   the constructed collection**." and resolution 3: "an element **consumed
//   by an owned ingress position inside the literal** leaves the aggregate at
//   construction — the owning collection's cascade owns it". §15.4 also names
//   the CONTEXT-TYPING rule the other positions rely on: a collection literal
//   "has no standalone type — it is CONTEXT-TYPED by the position it is
//   written in", so at a call argument the literal's target type is the
//   FORMAL's type, at a `return` it is the method's declared return type,
//   and at a field store it is the field's declared type.
//
//   §28.11, the element-slot policy: the owning family's slots are OWNED —
//   "every ingress member takes ownership, and the collection's `Dispose()`
//   cascades through every element" — so once the slot has consumed the
//   element, the collection's cascade is its ONLY disposer.
//
// => `Take([p])`, `return [p]` and `this.f := [p]` (over an owning-family
// target) all CONSUME `p`: `p` is moved-from (a later read of it is an
// error), the collection owns the element, and the collection's cascade
// disposes it exactly once.
//
// ORACLES. Rows 1 and 2 use `runAotChecked` — the strict oracle
// (fork-isolated compile + link + native exec) with the generated-code ASan
// leg (`opts.sanitizeAddress = true`), so a double free or a leak in the
// generated code fails the row. The programs repeat the transfer 200 times,
// so a per-iteration leak is visible to LeakSanitizer.
//
// ROW 1 is the issue's CALL-ARGUMENT repro — RED on the base: it compiles
// and aborts with an ASan heap-use-after-free.
// ROW 2 is the RETURN-position repro — RED on the base too, for the same
// reason.
// ROW 3 is the consume's own POST-STATE — a later read of the consumed
// binding is an error until reassigned (§28.3's consume table, row K3.1) —
// RED on the base: the base accepted the program, because the base did not
// consume the binding at all.
//
// The BORROWING-formal control (`Show([p])` over an `Array<Pt>` formal,
// which must NOT consume) is NOT a gtest row: it is green on the base, so it
// pins nothing here. It lives with the deciding spec sentence under
// corpus-candidates/ in the lane's probe directory.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <iostream>
#include <string>

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// The element type: a class with a destructor-bearing shape (a non-trivial
// dispose class, §28.9), so the owning collection's cascade really disposes
// the element and the double free is visible.
constexpr const char* kTypes =
    "interface IRank method Rank(): int; end IRank; "
    "class Pt: IRank "
    "  public v: int; "
    "  public constructor(v: int) this.v := v; end constructor; "
    "  public method Rank(): int return v; end Rank; "
    "end Pt; ";

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor LeakSanitizer fired.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

std::string program(const char* members, const char* body) {
    return std::string("module M; import System; ") + kTypes +
           "public class Program " + members +
           "  public static method Main(): int " + body +
           "  end Main; "
           "end Program;";
}

}  // namespace

// ROW 1 — the CALL-ARGUMENT position: the issue's own repro. `Take` takes
// the collection by an `owned OwningArray<Pt>` formal, so the literal's
// element slot is an owning slot and consumes the unmarked named owned
// local.
//
// RED on the base: the program compiled and aborted with an ASan
// heap-use-after-free (the collection's cascade and the local's own scope-end
// free disposing the same element).
BEZEL_TEST(ownership_owning_literal_consume_positions_9579,
           call_argument_literal_consumes_named_owned_local_spec_28_3_4) {
    auto r = runAotChecked(program(
        "  public static method Take(x: owned OwningArray<Pt>): int "
        "    using var hold := move x; "
        "    return hold.Count; "
        "  end Take; ",
        "    var i := 0; var acc := 0; "
        "    while i < 200 do "
        "      var p := new Pt(1); "
        "      acc := acc + Take([p]); "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine(acc); "
        "    return 0; "));
    expectClean(r, 0, "200\n");
}

// ROW 2 — the RETURN position: `Build` returns an `owned OwningArray<Pt>`,
// so the literal's element slot is an owning slot there too and consumes the
// unmarked named owned local.
//
// RED on the base: the program compiled and aborted with an ASan
// heap-use-after-free — the collection's cascade (in `Use`, which owns the
// returned collection) and the local's own scope-end free (in `Build`)
// disposing the same element.
BEZEL_TEST(ownership_owning_literal_consume_positions_9579,
           return_literal_consumes_named_owned_local_spec_28_3_4) {
    auto r = runAotChecked(program(
        "  public static method Build(): owned OwningArray<Pt> "
        "    var p := new Pt(1); return [p]; "
        "  end Build; "
        "  public static method Use(x: owned OwningArray<Pt>): int "
        "    using var h := move x; return h.Count; "
        "  end Use; ",
        "    var i := 0; var acc := 0; "
        "    while i < 200 do "
        "      acc := acc + Use(Build()); "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine(acc); "
        "    return 0; "));
    expectClean(r, 0, "200\n");
}

// ROW 3 — the consume's own POST-STATE (§28.3's consume table, row K3.1:
// "moved-from — a later read is an error until reassigned"): after the
// call-argument consume, a later read of the consumed binding is an error.
//
// RED on the base: the base accepted the program — it did not consume the
// binding at the call-argument position, so the later read was legal.
BEZEL_TEST(ownership_owning_literal_consume_positions_9579,
           call_argument_consumed_local_read_after_is_rejected_spec_28_3) {
    auto r = runAotChecked(program(
        "  public static method Take(x: owned OwningArray<Pt>): int "
        "    using var hold := move x; "
        "    return hold.Count; "
        "  end Take; ",
        "    var p := new Pt(1); "
        "    var n := Take([p]); "
        "    Console.WriteLine(p.v); "
        "    return 0; "));
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "owned value in `p` was already moved out at this point (§28.3)"));
}

// fix-forward #9579 — the CALL-ARGUMENT position reached through
// `handleDischarge` (a call that is a nested argument, a bare statement or a
// `return` operand). The first cut recorded the literal's consume BEFORE that
// walk read-checked the argument, so the read-check saw the binding it was
// about to consume as already moved out and rejected the issue's OWN repro
// with a false "already moved out" error. `p` is read exactly once in each
// program below, inside the literal: one legal consume (§28.3.4, K3.1;
// §15.4: "A collection literal has no standalone type. It is well-typed only
// in a context that provides the target type: a type annotation, or the
// parameter type of a method call.").
//
// ROWS 4-6 are RED on r30-c1 + 14c7e38d8 (the false rejection) and on
// r30-c1 alone (the ASan heap-use-after-free).

// ROW 4 — the issue's own repro: the literal's call is itself an argument.
BEZEL_TEST(ownership_owning_literal_consume_positions_9579,
           nested_call_argument_literal_consumes_once_spec_28_3_4) {
    auto r = runAotChecked(program(
        "  public static method Take(x: owned OwningArray<Pt>): int "
        "    using var hold := move x; "
        "    return hold.Count; "
        "  end Take; ",
        "    var i := 0; "
        "    while i < 200 do "
        "      var p := new Pt(1); "
        "      Console.WriteLine(Program.Take([p])); "
        "      i := i + 1; "
        "    end while; "
        "    return 0; "));
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "1\n";
    expectClean(r, 0, expected);
}

// ROW 5 — a BARE-STATEMENT call.
BEZEL_TEST(ownership_owning_literal_consume_positions_9579,
           bare_statement_call_argument_literal_consumes_once_spec_28_3_4) {
    auto r = runAotChecked(program(
        "  public static method Sink(x: owned OwningArray<Pt>) "
        "    using var h := move x; "
        "  end Sink; ",
        "    var i := 0; var acc := 0; "
        "    while i < 200 do "
        "      var p := new Pt(1); "
        "      Sink([p]); "
        "      acc := acc + 1; "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine(acc); "
        "    return 0; "));
    expectClean(r, 0, "200\n");
}

// ROW 6 — a `return` operand call.
BEZEL_TEST(ownership_owning_literal_consume_positions_9579,
           return_operand_call_argument_literal_consumes_once_spec_28_3_4) {
    auto r = runAotChecked(program(
        "  public static method Take(x: owned OwningArray<Pt>): int "
        "    using var hold := move x; "
        "    return hold.Count; "
        "  end Take; "
        "  public static method Go(): int "
        "    var p := new Pt(1); "
        "    return Take([p]); "
        "  end Go; ",
        "    var i := 0; var acc := 0; "
        "    while i < 200 do "
        "      acc := acc + Go(); "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine(acc); "
        "    return 0; "));
    expectClean(r, 0, "200\n");
}
