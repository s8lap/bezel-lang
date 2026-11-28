// Spec-derived regression tests for issue #9734: two borrow producers #9711
// left unclassified, so `move` of the local bound from them was accepted and
// the stored element was disposed twice (heap-use-after-free under ASan).
//
//  (1) `GetOrAdd`: stdlib §4.9 (v0.360) `OwningDictionary<K,V>.GetOrAdd(key,
//      factory: (K) -> owned V): V;  // returns borrow` and §4.8
//      `Dictionary<K,V>.GetOrAdd(key, factory): V`. The result is a borrow of
//      the now-stored value.
//  (2) a borrow `out` argument: stdlib §4.9 `TryGetValue(key: K, out value: V?):
//      bool;  // out is borrow`, §4.11 `OwningStack.TryPeek(out item: T?): bool;
//      // out is borrow` (and `OwningQueue`, `SortedDictionary`, `OwningSlotMap`
//      §4.21 "the out is a borrow"). The recipient is a borrow binding.
//
// Spec §28.3.7 (v0.360): `var b := owner; var c := move b; // error: b is a
// borrow; there is nothing to transfer`; §28.3.4 *Producers* "Any call"; §28.8.
//
// ORACLE: `runAotChecked`; every row is a compile-time rejection that pins the
// specific diagnostic text.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

void expectRejected(const JitResult& r, const char* name = "b") {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, (std::string("`move` is not admitted on a borrow: `") + name +
            "` is a borrow and carries no obligation to transfer")
               .c_str()));
}

constexpr const char* kHead =
    "module M; import System;\n"
    "class Pt\n"
    "  public v: int;\n"
    "  public constructor(v: int) this.v := v; end constructor;\n"
    "end Pt;\n"
    "class F\n"
    "  public static method Mk(k: string): owned Pt return new Pt(8); end Mk;\n"
    "end F;\n"
    "public class Program\n"
    "  public static method Main(): int\n";

std::string program(const std::string& body) {
    return std::string(kHead) + body +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

}  // namespace

// ROW 1 — stdlib §4.9 `OwningDictionary.GetOrAdd(...): V  // returns borrow`.
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_borrowed_getoradd_out_9734,
           move_of_owning_dictionary_getoradd_borrow_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    using var d := new OwningDictionary<string, Pt>();\n"
        "    var b := d.GetOrAdd(\"k\", lambda(k: string) => F.Mk(k));\n"
        "    using var y := move b;\n")));
}

// ROW 2 — stdlib §4.8 `Dictionary.GetOrAdd(key, factory): V`.
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_borrowed_getoradd_out_9734,
           move_of_dictionary_getoradd_borrow_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    using var p := new Pt(9);\n"
        "    var d := new Dictionary<string, Pt>();\n"
        "    var b := d.GetOrAdd(\"k\", lambda(k: string) => p);\n"
        "    using var y := move b;\n")));
}

// ---------------------------------------------------------------------------
// Gap 2: a borrow handed back through an `out` argument.
// ---------------------------------------------------------------------------

namespace {

std::string outProgram(const std::string& body) {
    return std::string(
               "module M; import System;\n"
               "class Pt\n"
               "  public v: int;\n"
               "  public constructor(v: int) this.v := v; end constructor;\n"
               "end Pt;\n"
               "public class Program\n"
               "  public static method Main(): int\n") +
           body +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

}  // namespace

// ROW 3 — the review's n13: a PRE-DECLARED recipient of `TryGetValue`, then an
// alias `c := b!`, then `move c`.
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_borrowed_getoradd_out_9734,
           move_of_alias_of_predeclared_trygetvalue_out_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(outProgram(
        "    using var d := new OwningDictionary<string, Pt>();\n"
        "    d.Add(\"k\", new Pt(3));\n"
        "    var b: Pt? := null;\n"
        "    var found := d.TryGetValue(\"k\", out b);\n"
        "    var c := b!;\n"
        "    using var y := move c;\n")), "c");
}

// ROW 4 — the review's n14: `OwningStack.TryPeek` (`// out is borrow`).
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_borrowed_getoradd_out_9734,
           move_of_alias_of_predeclared_trypeek_out_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(outProgram(
        "    using var st := new OwningStack<Pt>();\n"
        "    st.Push(new Pt(3));\n"
        "    var b: Pt? := null;\n"
        "    var found := st.TryPeek(out b);\n"
        "    var c := b!;\n"
        "    using var y := move c;\n")), "c");
}

// ROW 5 — the recipient itself, moved directly (declared local).
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_borrowed_getoradd_out_9734,
           move_of_predeclared_trygetvalue_out_recipient_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(outProgram(
        "    using var d := new OwningDictionary<string, Pt>();\n"
        "    d.Add(\"k\", new Pt(3));\n"
        "    var b: Pt? := null;\n"
        "    var found := d.TryGetValue(\"k\", out b);\n"
        "    using var y := move b;\n")), "b");
}

// ROW 6 — the INLINE spelling `out var b` in an `if` condition.
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_borrowed_getoradd_out_9734,
           move_of_inline_trygetvalue_out_var_recipient_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(outProgram(
        "    using var d := new OwningDictionary<string, Pt>();\n"
        "    d.Add(\"k\", new Pt(3));\n"
        "    if d.TryGetValue(\"k\", out var b) then\n"
        "      using var y := move b;\n"
        "    end;\n")), "b");
}

// ROW 7 — the inline spelling on `OwningQueue.TryPeek`, aliased.
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_borrowed_getoradd_out_9734,
           move_of_alias_of_inline_queue_trypeek_out_var_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(outProgram(
        "    using var q := new OwningQueue<Pt>();\n"
        "    q.Enqueue(new Pt(3));\n"
        "    var found := q.TryPeek(out var b);\n"
        "    var c := b!;\n"
        "    using var y := move c;\n")), "c");
}
