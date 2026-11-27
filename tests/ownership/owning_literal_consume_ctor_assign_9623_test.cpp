// Spec-derived regression tests for issue #9623: an owning-collection
// LITERAL's element slot must CONSUME an unmarked named owned local at the
// two positions #9579's fix (55b711722 + 8a2c97dc2) did not reach:
//
//   * a CONSTRUCTOR argument:          `new Holder([p])`
//   * an ASSIGNMENT to an existing binding: `arr := [p]`
//
// THE DEFECT (MEASURED on r30-c1 @ da352af13, `bezelc --sanitize=address`,
// ASAN_OPTIONS=detect_leaks=1): both positions compiled and aborted with an
// AddressSanitizer heap-use-after-free. The element sat in the collection's
// OWNED slot as a BORROW of `p`: the collection's cascade disposed it and
// `p`'s own scope-end free disposed it again. A later read of `p` was
// accepted, too. Two further spellings of the assignment position were
// REJECTED with §28.11's borrowing-collection store rule ("borrow of `p`
// copied into a collection at this construction would outlive its source"),
// because the base saw the element as a borrow — an outer-scope local
// (`arr := [p, q]` where `arr` is declared outside the loop) and an
// implicit-`this` owned field (`items := [p]`).
//
// THE SPEC (v0.360) — the same rule #9579 applied, at two more positions:
//
//   §15.4: "A collection literal has no standalone type. It is well-typed
//   only in a context that provides the target type: a type annotation, or
//   the parameter type of a method call." and "For owning targets, the
//   literal's element expressions must produce owned values; ownership
//   transfers from each expression into the constructed collection."
//
//   §28.3.4, the producers table, the owned-local-read row: the read of an
//   owned local is classified by its position; "In an owned-consuming
//   position, the read transfers ownership out of `x` and `x` takes the
//   consume table's post-state".
//
//   §28.3, the consume table, row K3.1: "store into an `owned` field or
//   owning-collection slot ... | none — the declared slot announces
//   (marker-free) | moved-from — a later read is an error until reassigned".
//
//   §28.11, the element-slot policy: the owning family's slots are owned and
//   "the collection's `Dispose()` cascades through every element".
//
// => at a constructor parameter of an owning-family type, and at an
// assignment to a binding of an owning-family type, `[p]` CONSUMES `p`: the
// collection owns the element and disposes it exactly once, and a later read
// of `p` is an error.
//
// ORACLE: `runAotChecked` (fork-isolated compile + link + native exec) with
// the generated-code ASan/LSan leg. The accepting programs repeat the
// transfer 200 times so a per-iteration leak is visible. Every row is RED on
// r30-c1 @ da352af13: the accepting rows aborted with a heap-use-after-free
// (or were falsely rejected, where noted), and the rejecting rows were
// accepted.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <iostream>
#include <string>

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// The element type, a class the owning collection's cascade really disposes,
// and two holders whose constructors take an owning-family formal.
constexpr const char* kTypes =
    "class Pt "
    "  public v: int; "
    "  public constructor(v: int) this.v := v; end constructor; "
    "end Pt; "
    "class Holder "
    "  public owned items: OwningArray<Pt>; "
    "  public constructor(xs: owned OwningArray<Pt>) this.items := xs; end constructor; "
    "end Holder; "
    "class Holder2 "
    "  public owned items: OwningArray<Pt>; "
    "  public tag: int; "
    "  public constructor(xs: owned OwningArray<Pt>, tag: int) "
    "    this.items := xs; this.tag := tag; "
    "  end constructor; "
    "end Holder2; "
    "class Bag "
    "  public owned items: OwningArray<Pt>; "
    "  public constructor() this.items := []; end constructor; "
    "  public method Put(): int "
    "    var p := new Pt(10); items := [p]; return items[0].v; "
    "  end Put; "
    "end Bag; "
    "class Peek "
    "  public n: int; "
    "  public constructor(xs: OwningArray<Pt>) this.n := xs.Count; end constructor; "
    "end Peek; ";

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing and AddressSanitizer did not fire.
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

// Compiled, the sanitizer leg ran, exited with `exitCode`, printed exactly
// `out`, and neither sanitizer fired.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

// Rejected at compile time with the consume's post-state error on `p`.
void expectReadAfterConsumeRejected(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "owned value in `p` was already moved out at this point (§28.3)"));
}

std::string program(const char* members, const char* body) {
    return std::string("module M; import System; ") + kTypes +
           "public class Program " + members +
           "  public static method Main(): int " + body +
           "  end Main; "
           "end Program;";
}

// A 200-iteration loop around `stmt`, printing `acc` at the end.
std::string loop(const char* members, const char* stmt) {
    const std::string body = std::string(
        "    var i := 0; var acc := 0; "
        "    while i < 200 do ") + stmt +
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine(acc); "
        "    return 0; ";
    return std::string("module M; import System; ") + kTypes +
           "public class Program " + members +
           "  public static method Main(): int " + body +
           "  end Main; "
           "end Program;";
}

}  // namespace

// ---- the CONSTRUCTOR-ARGUMENT position ------------------------------------

// ROW 1 — the issue's q06 repro: a ctor argument in a local declaration's
// initializer (`recordMovesIn`'s NewExpr arm).
// RED on the base: ASan heap-use-after-free.
BEZEL_TEST(ownership_owning_literal_consume_ctor_assign_9623,
           ctor_argument_literal_consumes_named_owned_local_spec_15_4) {
    auto r = runAotChecked(loop("",
        "      var p := new Pt(1); var h := new Holder([p]); "
        "      acc := acc + h.items[0].v; "));
    expectClean(r, 0, "200\n");
}

// ROW 2 — a ctor that is a `return` operand (`handleDischarge`'s NewExpr arm).
// RED on the base: ASan heap-use-after-free.
BEZEL_TEST(ownership_owning_literal_consume_ctor_assign_9623,
           return_operand_ctor_argument_literal_consumes_once_spec_15_4) {
    auto r = runAotChecked(loop(
        "  public static method Make(): owned Holder "
        "    var p := new Pt(2); return new Holder([p]); "
        "  end Make; ",
        "      var h := Make(); acc := acc + h.items[0].v; "));
    expectClean(r, 0, "400\n");
}

// ROW 3 — a ctor that is the argument of a BARE-STATEMENT call
// (`handleDischarge` recursing into the NewExpr argument).
// RED on the base: ASan heap-use-after-free.
BEZEL_TEST(ownership_owning_literal_consume_ctor_assign_9623,
           bare_statement_nested_ctor_argument_literal_consumes_once_spec_15_4) {
    auto r = runAotChecked(program(
        "  public static method Use(h: owned Holder) "
        "    using var hh := move h; Console.Write(hh.items[0].v); "
        "  end Use; ",
        "    var i := 0; "
        "    while i < 200 do "
        "      var p := new Pt(3); Use(new Holder([p])); "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine(\"\"); "
        "    return 0; "));
    expectClean(r, 0, std::string(200, '3') + "\n");
}

// ROW 4 — NAMED, reordered ctor arguments: the literal is bound to its
// formal by name (§22.5), through the same `boundParamIndex` binding.
// RED on the base: ASan heap-use-after-free.
BEZEL_TEST(ownership_owning_literal_consume_ctor_assign_9623,
           named_ctor_argument_literal_consumes_named_owned_local_spec_22_5) {
    auto r = runAotChecked(loop("",
        "      var p := new Pt(7); var h := new Holder2(tag := 1, xs := [p]); "
        "      acc := acc + h.items[0].v + h.tag; "));
    expectClean(r, 0, "1600\n");
}

// ROW 5 — a NON-`owned` ctor formal of an owning-family type
// (`xs: OwningArray<Pt>`): the literal is still an owning collection (§15.4:
// it is typed by the parameter), so its slot consumes `p`, and the temporary
// collection's cascade is the element's only disposer.
// RED on the base: ASan heap-use-after-free.
BEZEL_TEST(ownership_owning_literal_consume_ctor_assign_9623,
           borrowed_owning_ctor_formal_literal_consumes_once_spec_15_4) {
    auto r = runAotChecked(loop("",
        "      var p := new Pt(9); var k := new Peek([p]); acc := acc + k.n; "));
    expectClean(r, 0, "200\n");
}

// ROW 6 — the issue's s14 repro: the consume's POST-STATE (§28.3, K3.1:
// "moved-from — a later read is an error until reassigned").
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_owning_literal_consume_ctor_assign_9623,
           ctor_argument_consumed_local_read_after_is_rejected_spec_28_3) {
    auto r = runAotChecked(program("",
        "    var p := new Pt(6); var h := new Holder([p]); "
        "    Console.WriteLine(p.v); return 0; "));
    expectReadAfterConsumeRejected(r);
}

// ---- the ASSIGNMENT-to-an-existing-binding position -----------------------

// ROW 7 — the issue's q13 repro: `arr := [p]` over an `OwningArray<Pt>` local.
// RED on the base: ASan heap-use-after-free.
BEZEL_TEST(ownership_owning_literal_consume_ctor_assign_9623,
           assignment_literal_consumes_named_owned_local_spec_15_4) {
    auto r = runAotChecked(loop("",
        "      var arr: OwningArray<Pt> := []; var p := new Pt(1); "
        "      arr := [p]; acc := acc + arr[0].v; "));
    expectClean(r, 0, "200\n");
}

// ROW 8 — an OUTER-scope local reassigned inside the loop with two locals.
// RED on the base: REJECTED with §28.11's borrowing-collection store rule
// (the base saw each element as a borrow of a binding the collection
// outlives); the elements are consumed, so there is no borrow to outlive.
BEZEL_TEST(ownership_owning_literal_consume_ctor_assign_9623,
           outer_local_assignment_literal_consumes_both_locals_spec_28_11) {
    auto r = runAotChecked(program("",
        "    var i := 0; var acc := 0; "
        "    var arr: OwningArray<Pt> := []; "
        "    while i < 200 do "
        "      var p := new Pt(3); var q := new Pt(4); "
        "      arr := [p, q]; acc := acc + arr[0].v + arr[1].v; "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine(acc); "
        "    return 0; "));
    expectClean(r, 0, "1400\n");
}

// ROW 9 — an `owned` PARAMETER as the element (`nullsSourceSlot` path).
// RED on the base: ASan heap-use-after-free.
BEZEL_TEST(ownership_owning_literal_consume_ctor_assign_9623,
           assignment_literal_consumes_owned_parameter_spec_28_3_4) {
    auto r = runAotChecked(loop(
        "  public static method Fill(p: owned Pt): int "
        "    var arr: OwningArray<Pt> := []; arr := [p]; return arr[0].v; "
        "  end Fill; ",
        "      acc := acc + Fill(new Pt(8)); "));
    expectClean(r, 0, "1600\n");
}

// ROW 10 — an IMPLICIT-`this` owned field as the assignment target
// (`items := [p]`, the bare-identifier spelling of #9579's `this.items`
// field-store position).
// RED on the base: REJECTED with §28.11's borrowing-collection store rule.
BEZEL_TEST(ownership_owning_literal_consume_ctor_assign_9623,
           implicit_this_field_assignment_literal_consumes_spec_28_3) {
    auto r = runAotChecked(program("",
        "    var i := 0; var acc := 0; "
        "    using var b := new Bag(); "
        "    while i < 200 do "
        "      acc := acc + b.Put(); "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine(acc); "
        "    return 0; "));
    expectClean(r, 0, "2000\n");
}

// ROW 11 — the consume's POST-STATE at the assignment position.
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_owning_literal_consume_ctor_assign_9623,
           assignment_consumed_local_read_after_is_rejected_spec_28_3) {
    auto r = runAotChecked(program("",
        "    var arr: OwningArray<Pt> := []; var p := new Pt(2); "
        "    arr := [p]; Console.WriteLine(p.v); return arr.Count; "));
    expectReadAfterConsumeRejected(r);
}
