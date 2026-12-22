// Spec-derived regression tests for issues #9865 and #9859: a lambda that
// writes a BORROW into a captured local keeps that borrow in the local's
// source set for the whole enclosing body (follow-ups to #9795).
//
// §28.3.8 provenance clause 1 (v0.360): a captured binding "holds ... every
// value it is ever assigned: its set is the union, over its initializer and
// every assignment to it in any body — ... a `ref` or `out` location's
// post-call set ... included — ... whatever the assignment's position
// relative to the capture or to the read. Captures share one cell (§27.5) and
// the analysis follows no invocation, so no assignment to a captured binding
// is ordered against a closure's reads of it". §27.5: "A captured variable
// therefore has one source set at every read, inside or outside the lambda".
//
// #9865: an OWNED reassignment of the captured local in the enclosing body
// after the lambda is formed wiped the #9795 borrow mark. The lambda's borrow
// is still in the binding's set at that store, so the store is §28.3.3 *State
// match on reassignment* rule 1's borrowed-state half: "a borrowed-state LHS
// requires a borrow (or `null`) RHS" ("the mismatch would silently drop or
// double-hold a disposal obligation" — once the lambda runs its write drops
// the owned value, and the binding's `move` or scope end disposes the
// dictionary's element: MEASURED an ASan heap-use-after-free on r30-c1, with
// and without the `move`). A borrow or `null` reassignment is admitted and
// leaves the lambda's borrow in the set, so a later `move` is still §28.3.7's
// "`b` is a borrow; there is nothing to transfer".
//
// Every reject row below was MEASURED red on r30-c1 (the program compiled
// clean).
//
// per §28.3.8, §27.5, §28.3.3, §28.3.7 (v0.360)

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/run_under_asan.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

void expectOwnedStoreRejected(const JitResult& r, const char* name = "b") {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, (std::string("cannot assign an owned value to `") + name + "`: `" +
            name + "` is in the BORROWED state")
               .c_str()));
}

void expectMoveRejected(const JitResult& r, const char* name = "b") {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, (std::string("`move` is not admitted on a borrow: `") + name +
            "` is a borrow and carries no obligation to transfer")
               .c_str()));
}

std::string program(const std::string& body) {
    return std::string(
               "module M; import System;\n"
               "class Pt\n"
               "  public v: int;\n"
               "  public constructor(v: int) this.v := v; end constructor;\n"
               "end Pt;\n"
               "public class Program\n"
               "  public static method Mk(v: int): owned Pt => new Pt(v);\n"
               "  public static method Main(): int\n"
               "    var sum := 0;\n") +
           body +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

const char* kDict =
    "    using var d := new OwningDictionary<string, Pt>();\n"
    "    d.Add(\"k\", new Pt(3));\n"
    "    var b: Pt? := null;\n";

}  // namespace

// ===================== #9865 — the mark survives an enclosing assignment ====

// ROW 1 — the issue's repro: the lambda is formed, `b` is reassigned a fresh
// owned value, the lambda is called (its `out` write drops the `Pt(5)`), then
// `move b` takes the dictionary's element.
BEZEL_TEST(ownership_lambda_capture_borrow_source_9865,
           owned_reassign_after_lambda_out_write_called_then_move_is_rejected_spec_28_3_8) {
    expectOwnedStoreRejected(runAotChecked(program(
        std::string(kDict) +
        "    var f := lambda() => d.TryGetValue(\"k\", out b);\n"
        "    b := new Pt(5);\n"
        "    var ok := f();\n"
        "    using var y := move b;\n"
        "    sum += y!.v;\n")));
}

// ROW 2 — no `move`: the binding's scope end disposes the element the lambda
// wrote (MEASURED heap-use-after-free on r30-c1), so the store itself is the
// rejection site, not the `move`.
BEZEL_TEST(ownership_lambda_capture_borrow_source_9865,
           owned_reassign_after_lambda_out_write_called_no_move_is_rejected_spec_28_3_8) {
    expectOwnedStoreRejected(runAotChecked(program(
        std::string(kDict) +
        "    var f := lambda() => d.TryGetValue(\"k\", out b);\n"
        "    b := new Pt(5);\n"
        "    var ok := f();\n"
        "    sum += b!.v;\n")));
}

// ROW 3 — the lambda is NEVER called: "the analysis follows no invocation"
// (clause 1), the same reading as #9795's never-called row.
BEZEL_TEST(ownership_lambda_capture_borrow_source_9865,
           owned_reassign_after_never_called_lambda_out_write_is_rejected_spec_28_3_8) {
    expectOwnedStoreRejected(runAotChecked(program(
        std::string(kDict) +
        "    var f := lambda() => d.TryGetValue(\"k\", out b);\n"
        "    b := new Pt(5);\n"
        "    using var y := move b;\n"
        "    sum += y!.v;\n")));
}

// ROW 4 — the owned RHS is an `owned`-returning call, and the lambda is
// block-bodied.
BEZEL_TEST(ownership_lambda_capture_borrow_source_9865,
           owned_call_reassign_after_block_lambda_out_write_is_rejected_spec_28_3_8) {
    expectOwnedStoreRejected(runAotChecked(program(
        std::string(kDict) +
        "    var f := lambda() => do\n"
        "      var ok := d.TryGetValue(\"k\", out b);\n"
        "    end;\n"
        "    b := Mk(5);\n"
        "    f();\n"
        "    sum += b!.v;\n")));
}

// ROW 5 — the owned RHS is a marked transfer from another owned local.
BEZEL_TEST(ownership_lambda_capture_borrow_source_9865,
           move_transfer_reassign_after_lambda_out_write_is_rejected_spec_28_3_8) {
    expectOwnedStoreRejected(runAotChecked(program(
        std::string(kDict) +
        "    var e := new Pt(7);\n"
        "    var f := lambda() => d.TryGetValue(\"k\", out b);\n"
        "    b := move e;\n"
        "    var ok := f();\n"
        "    sum += b!.v;\n")));
}

// ROW 6 — a `null` reassignment is admitted (a borrowed-state LHS takes
// `null`), and the lambda's borrow stays in the set: the later `move b` is
// §28.3.7's rejection (before the fix `b` was polymorphic-null again, the
// `move` was accepted, and `y` took the dictionary's element).
BEZEL_TEST(ownership_lambda_capture_borrow_source_9865,
           null_reassign_after_lambda_out_write_then_move_is_rejected_spec_28_3_8) {
    expectMoveRejected(runAotChecked(program(
        std::string(kDict) +
        "    var f := lambda() => d.TryGetValue(\"k\", out b);\n"
        "    b := null;\n"
        "    var ok := f();\n"
        "    using var y := move b;\n"
        "    sum += y!.v;\n")));
}

// ROW 7 (base-green control; an ASan leg a corpus case cannot express) — the
// lambda's write is legal, `b` is reassigned `null` and a fresh owned value
// goes to a DIFFERENT local, `b` is read after the call and that other local
// is moved. 200 iterations under ASan + LSan: nothing freed twice or leaked.
// Red under a wrong fix that rejects every enclosing assignment to `b`, or
// that rejects an owned store to any local once a lambda is formed.
BEZEL_TEST(ownership_lambda_capture_borrow_source_9865,
           null_reassign_and_owned_store_to_other_local_loop_asan_clean_spec_28_3_8) {
    const std::string src =
        "module M; import System;\n"
        "class Pt\n"
        "  public v: int;\n"
        "  public constructor(v: int) this.v := v; end constructor;\n"
        "end Pt;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var sum := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      using var d := new OwningDictionary<string, Pt>();\n"
        "      d.Add(\"k\", new Pt(i));\n"
        "      var b: Pt? := null;\n"
        "      var e: Pt? := null;\n"
        "      var f := lambda() => d.TryGetValue(\"k\", out b);\n"
        "      b := null;\n"
        "      e := new Pt(1);\n"
        "      f();\n"
        "      using var y := move e;\n"
        "      sum += b!.v + y!.v - 1;\n"
        "      i += 1;\n"
        "    end;\n"
        "    if sum = 19900 then return 0; end;\n"
        "    return 2;\n"
        "  end Main;\n"
        "end Program;\n";
    BEZEL_EXPECT_EQ(bezel::test::runUnderAsanValue(
                        src, 0, "bezel_9865_lambda_null_reassign"),
                    0);
}

// ===================== #9859 — a borrow assigned with `:=` in the lambda ====
//
// §28.3.8 clause 1 counts "every assignment to it in any body", so a lambda's
// `b := o;` (an unmarked read of the captured owned `o`, a borrow — §28.3
// *Captured owned bindings*: "reads borrow") puts `o`'s borrow in the
// enclosing `b`'s set, and `move b` is §28.3.7's rejection. Before the fix the
// `move` was accepted and `o` was disposed twice (MEASURED ASan
// heap-use-after-free on r30-c1).

namespace {

const char* kOwner =
    "    using var o := new Pt(3);\n"
    "    var b: Pt? := null;\n";

}  // namespace

// ROW 8 — the issue's repro.
BEZEL_TEST(ownership_lambda_capture_borrow_source_9859,
           lambda_assigns_borrow_of_owned_local_called_then_move_is_rejected_spec_28_3_8) {
    expectMoveRejected(runAotChecked(program(
        std::string(kOwner) +
        "    var f := lambda() => do b := o; end;\n"
        "    f();\n"
        "    using var y := move b;\n"
        "    sum += y!.v;\n")));
}

// ROW 9 — the lambda is never called ("the analysis follows no invocation").
BEZEL_TEST(ownership_lambda_capture_borrow_source_9859,
           never_called_lambda_assigns_borrow_then_move_is_rejected_spec_28_3_8) {
    expectMoveRejected(runAotChecked(program(
        std::string(kOwner) +
        "    var f := lambda() => do b := o; end;\n"
        "    using var y := move b;\n"
        "    sum += y!.v;\n")));
}

// ROW 10 — the RHS is a borrow (alias) of the owner, so the alias chain's root
// is the owner.
BEZEL_TEST(ownership_lambda_capture_borrow_source_9859,
           lambda_assigns_alias_of_owned_local_then_move_is_rejected_spec_28_3_8) {
    expectMoveRejected(runAotChecked(program(
        std::string(kOwner) +
        "    var a := o;\n"
        "    var f := lambda() => do b := a; end;\n"
        "    f();\n"
        "    using var y := move b;\n"
        "    sum += y!.v;\n")));
}

// ROW 11 — the store sits in an `if` inside the lambda, which takes a
// parameter.
BEZEL_TEST(ownership_lambda_capture_borrow_source_9859,
           lambda_assigns_borrow_under_if_then_move_is_rejected_spec_28_3_8) {
    expectMoveRejected(runAotChecked(program(
        std::string(kOwner) +
        "    var f := lambda(k: int) => do\n"
        "      if k > 0 then b := o; end;\n"
        "    end;\n"
        "    f(1);\n"
        "    using var y := move b;\n"
        "    sum += y!.v;\n")));
}

// ROW 12 — the store sits in a lambda nested in the formed one.
BEZEL_TEST(ownership_lambda_capture_borrow_source_9859,
           nested_lambda_assigns_borrow_then_move_is_rejected_spec_28_3_8) {
    expectMoveRejected(runAotChecked(program(
        std::string(kOwner) +
        "    var f := lambda() => do\n"
        "      var g := lambda() => do b := o; end;\n"
        "      g();\n"
        "    end;\n"
        "    f();\n"
        "    using var y := move b;\n"
        "    sum += y!.v;\n")));
}

// ROW 13 — with #9865: an owned store in the enclosing body to the `b` the
// lambda assigns a borrow into is §28.3.3 rule 1's rejection (the binding's
// scope end would dispose `o` once the lambda runs).
BEZEL_TEST(ownership_lambda_capture_borrow_source_9859,
           owned_reassign_after_lambda_assigns_borrow_is_rejected_spec_28_3_8) {
    expectOwnedStoreRejected(runAotChecked(program(
        std::string(kOwner) +
        "    var f := lambda() => do b := o; end;\n"
        "    b := new Pt(5);\n"
        "    f();\n"
        "    sum += b!.v;\n")));
}

// ROW 14 — the same lambda also assigns a FRESH OWNED value to another captured
// local `c`: a compile error since v0.365 (#10753, §28.3 *Captured owned
// bindings*), whatever `c`'s state. Only the store into `c` is reported; the
// borrow stored in `b` stays admitted.
BEZEL_TEST(ownership_lambda_capture_borrow_source_9859,
           lambda_owned_store_in_captured_local_is_rejected_spec_28_3) {
    const std::string src =
        "module M; import System;\n"
        "class Pt\n"
        "  public v: int;\n"
        "  public constructor(v: int) this.v := v; end constructor;\n"
        "end Pt;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var sum := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      using var o := new Pt(i);\n"
        "      var b: Pt? := null;\n"
        "      var c: Pt? := null;\n"
        "      var f := lambda() => do c := new Pt(1); b := o; end;\n"
        "      f();\n"
        "      using var y := move c;\n"
        "      sum += b!.v + y!.v - 1;\n"
        "      i += 1;\n"
        "    end;\n"
        "    if sum = 19900 then return 0; end;\n"
        "    return 2;\n"
        "  end Main;\n"
        "end Program;\n";
    const JitResult r = runAot(src);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "cannot store an owned value in captured `c` inside a closure"));
    BEZEL_EXPECT_FALSE(bezel::test::diagnosticMessageContains(
        r, "in captured `b` inside a closure"));
}
