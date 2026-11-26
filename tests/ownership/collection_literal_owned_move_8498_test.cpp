// Spec-derived regression tests for issue #8498: a collection-literal local
// that is NOT provably flat was classified a BORROW, so `Take(move a)` into an
// `owned` parameter was rejected with §28.8's "a borrow cannot be passed where
// an `owned` value is required" — where §28.3.4 (v0.359) classifies every
// collection literal targeting a reference type as **Owned**.
//
// The spec sentences that decide the outcome (v0.359):
//
//   §28.3.4, the producers table: "Collection literal (`[1, 2, 3]`) targeting
//   a reference type (`Array<T>`, `OwningArray<T>`, `Set<T>`, `Dictionary<K, V>`,
//   etc.) | **Owned**" — with NO element condition.
//
//   §28.3.3: "`var x := expr;` takes the ownership state of `expr`".
//
//   §15.4, the literal-tree ownership rule: "The fresh nodes of a collection
//   literal — nested literal nodes, fresh producer elements (`new` expressions
//   and `owned`-returning calls in element position), and any element
//   expression whose arm-meet classification is owned ... — form an aggregate
//   per maximal borrowing-family subtree. Each aggregate is owned by whatever
//   owns its subtree's root: ... an `owned` parameter or return through which
//   the container transfers ... The compiler frees the aggregate — all nodes,
//   one obligation — at that owner's release point. Aggregate membership is
//   fixed at construction; borrowed elements ... are never members and are
//   never freed with it."
//
//   §15.4, resolution 3: "an element consumed by an owned ingress position
//   inside the literal leaves the aggregate at construction" — an
//   owning-family literal's elements are consumed by the collection's own
//   owned slots, so such a literal carries no aggregate member.
//
// => A literal local whose tree carries NO aggregate member — every element is
// a value, a copy or a BORROW — is Owned, and `move a` may take it. A literal
// whose tree DOES carry a member (a nested literal, a fresh producer element,
// a §8.6 box) keeps the pre-#8498 classification: its aggregate's release
// through an `owned` sink is #2699's unfinished stage 2 (the receiver frees the
// container, not the literal's interior nodes).
//
// ORACLES. The accept rows use `runAotChecked` (compiled, linked, run; the
// ASan leg runs under BEZEL_AOT_FORCE_SANITIZE=address). On the pre-fix
// compiler every row below is RED: the program is rejected at compile time
// with §28.8's borrow diagnostic. The rows repeat the transfer 200 times so a
// per-iteration leak of the moved literal is visible to LeakSanitizer.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAotChecked;

namespace {

constexpr const char* kRankTypes =
    "interface IRank method Rank(): int; end IRank; "
    "class Pt: IRank "
    "  public v: int; "
    "  public constructor(v: int) this.v := v; end constructor; "
    "  public method Rank(): int return v; end Rank; "
    "end Pt; ";

// The program under test: `types` are MODULE-level declarations (the
// interface / class / record the row needs), `members` are the class's own
// members (the §28.8 owned sink), and `body` is `Main`'s body.
std::string program(const char* types, const char* members, const char* body) {
    return std::string("module M; import System; ") + types +
           "public class Program " + members +
           "  public static method Main(): int " + body +
           "  end Main; "
           "end Program;";
}

}  // namespace

// The BORROW-ELEMENT family (§28.3.4 / §15.4, v0.359): a class-typed element
// read through a MEMBER is a borrow (§28.3.4: "Field access `obj.f` where `f`
// is `owned` | Borrowed (source: `obj`)"), so it is never a member of the
// literal's aggregate (§15.4: "borrowed elements ... are never members and are
// never freed with it") and the literal local is Owned.
//
// RED on the pre-fix compiler: the narrow #7980 whitelist admitted only `null`
// and an unmarked named binding in a class/interface slot, so this program was
// rejected with §28.8's borrow diagnostic.
BEZEL_TEST(ownership_collection_literal_owned_move_8498,
           member_read_element_literal_moved_spec_28_3_4) {
    auto r = runAotChecked(program(
        "interface IRank method Rank(): int; end IRank; "
        "class Pt: IRank "
        "  public v: int; "
        "  public constructor(v: int) this.v := v; end constructor; "
        "  public method Rank(): int return v; end Rank; "
        "end Pt; "
        "class Box "
        "  public owned f: Pt?; "
        "  public constructor() this.f := null; end constructor; "
        "end Box; ",
        "  public static method Take(x: owned Array<IRank>): int "
        "    using var hold := move x; "
        "    return hold.Count; "
        "  end Take; ",
        "    var i := 0; var acc := 0; "
        "    while i < 200 do "
        "      var b := new Box(); "
        "      b.f := new Pt(3); "
        "      var arr: Array<IRank> := [b.f!]; "
        "      acc := acc + Take(move arr); "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine(acc); "
        "    return 0; "));
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
}

// The INDEXER-read twin of the row above (§28.3.4: "Indexer access `coll[i]` |
// Borrowed"): a borrow of the element's original holder.
BEZEL_TEST(ownership_collection_literal_owned_move_8498,
           indexer_read_element_literal_moved_spec_28_3_4) {
    auto r = runAotChecked(program(
        kRankTypes,
        "  public static method Take(x: owned Array<IRank>): int "
        "    using var hold := move x; "
        "    return hold.Count; "
        "  end Take; ",
        "    var i := 0; var acc := 0; "
        "    using var xs := new Array<IRank>(); "
        "    using var p := new Pt(3); "
        "    xs.Add(p); "
        "    while i < 200 do "
        "      var arr: Array<IRank> := [xs[0]]; "
        "      acc := acc + Take(move arr); "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine(acc); "
        "    return 0; "));
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
}

// The CALL-result twin (§28.3.4's announcement table, row 4: an instance call
// returning a plain class type is Borrowed — source the receiver).
BEZEL_TEST(ownership_collection_literal_owned_move_8498,
           call_result_element_literal_moved_spec_28_3_4) {
    auto r = runAotChecked(program(
        "interface IRank method Rank(): int; end IRank; "
        "class Pt: IRank "
        "  public v: int; "
        "  public constructor(v: int) this.v := v; end constructor; "
        "  public method Rank(): int return v; end Rank; "
        "  public method Peek(): Pt? return this; end Peek; "
        "end Pt; ",
        "  public static method Take(x: owned Array<IRank>): int "
        "    using var hold := move x; "
        "    return hold.Count; "
        "  end Take; ",
        "    var i := 0; var acc := 0; "
        "    while i < 200 do "
        "      using var p := new Pt(3); "
        "      var arr: Array<IRank> := [p.Peek()!]; "
        "      acc := acc + Take(move arr); "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine(acc); "
        "    return 0; "));
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
}

// The CAST twin (§28.3.4: "`x as T` | Borrowed (source: same as `x`'s source
// if `x` is borrowed; `x` itself if `x` is owned)" — the cast does not move
// from `x`).
BEZEL_TEST(ownership_collection_literal_owned_move_8498,
           cast_element_literal_moved_spec_28_3_4) {
    auto r = runAotChecked(program(
        kRankTypes,
        "  public static method Take(x: owned Array<IRank?>): int "
        "    using var hold := move x; "
        "    return hold.Count; "
        "  end Take; ",
        "    var i := 0; var acc := 0; "
        "    while i < 200 do "
        "      using var o := new Pt(3); "
        "      var arr: Array<IRank?> := [o as IRank]; "
        "      acc := acc + Take(move arr); "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine(acc); "
        "    return 0; "));
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
}

// The OWNING-FAMILY literal (§15.4 resolution 3, v0.359): an owning slot
// CONSUMES the element ("the literal's element expressions must produce owned
// values; ownership transfers from each expression into the constructed
// collection"), so the element leaves the aggregate at construction and the
// collection's own cascade frees it — the literal local is Owned and movable.
//
// RED on the pre-fix compiler: the narrow #7980 whitelist admitted an
// owning-family literal only when it was EMPTY.
BEZEL_TEST(ownership_collection_literal_owned_move_8498,
           owning_family_literal_moved_spec_15_4_res_3) {
    auto r = runAotChecked(program(
        "class Pt "
        "  public v: int; "
        "  public constructor(v: int) this.v := v; end constructor; "
        "end Pt; ",
        "  public static method Take(x: owned OwningArray<Pt>): int "
        "    using var hold := move x; "
        "    return hold.Count; "
        "  end Take; ",
        "    var i := 0; var acc := 0; "
        "    while i < 200 do "
        "      var arr: OwningArray<Pt> := [new Pt(1)]; "
        "      acc := acc + Take(move arr); "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine(acc); "
        "    return 0; "));
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
}

// A RECORD-typed element slot (§28.11's element-slot table, the "value type
// (non-move-only)" row: the slot COPIES the value): the element is a value,
// never a fresh node, so the literal local is Owned (§28.3.4).
//
// RED on the pre-fix compiler: the narrow #7980 whitelist declined every slot
// type other than a primitive, an enum, a class/interface and the empty
// owning-family literal.
BEZEL_TEST(ownership_collection_literal_owned_move_8498,
           record_element_literal_moved_spec_28_3_4) {
    auto r = runAotChecked(program(
        "record Point(X: int, Y: int); ",
        "  public static method Take(x: owned Array<Point>): int "
        "    using var hold := move x; "
        "    return hold[0].X; "
        "  end Take; ",
        "    var i := 0; var acc := 0; "
        "    while i < 200 do "
        "      var pt := new Point(1, 2); "
        "      var arr: Array<Point> := [pt]; "
        "      acc := acc + Take(move arr); "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine(acc); "
        "    return 0; "));
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
}

// A BUILTIN-COLLECTION element slot holding BORROWED inner collections (§28.11:
// a borrowing collection is "a transit point, not a source" — the inner
// collection's holder keeps the obligation): the elements are borrows, never
// members of the literal's aggregate, so the literal local is Owned.
BEZEL_TEST(ownership_collection_literal_owned_move_8498,
           builtin_collection_element_literal_moved_spec_28_3_4) {
    auto r = runAotChecked(program(
        "",
        "  public static method Take(x: owned Array<Array<int>>): int "
        "    using var hold := move x; "
        "    return hold.Count; "
        "  end Take; ",
        "    var i := 0; var acc := 0; "
        "    using var xs := new Array<int>(); "
        "    xs.Add(1); "
        "    using var ys := new Array<int>(); "
        "    ys.Add(2); "
        "    while i < 200 do "
        "      var arr: Array<Array<int>> := [xs, ys]; "
        "      acc := acc + Take(move arr); "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine(acc); "
        "    return 0; "));
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("400\n"));
}

// The EMPTY twin of the row above: an empty literal fills neither slot, so it
// carries no member at all and the local is Owned (§28.3.4). The sink counts
// the ITERATIONS (`Count + 1`), because an empty array's `Count` is 0.
BEZEL_TEST(ownership_collection_literal_owned_move_8498,
           empty_builtin_collection_literal_moved_spec_28_3_4) {
    auto r = runAotChecked(program(
        "",
        "  public static method Take(x: owned Array<Array<int>>): int "
        "    using var hold := move x; "
        "    return hold.Count + 1; "
        "  end Take; ",
        "    var i := 0; var acc := 0; "
        "    while i < 200 do "
        "      var arr: Array<Array<int>> := []; "
        "      acc := acc + Take(move arr); "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine(acc); "
        "    return 0; "));
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
}

// The REASSIGNED form (§28.7, v0.359): the displaced literal is freed by the
// drop-on-overwrite, and the final value (the `new` twin) is what the scope
// end disposes. The §28.3 must-use warning the reassigned local draws is the
// `new` twin's own lint (§28.9's trivial-dispose exemption does not apply to a
// literal binding) — the program still runs clean.
//
// RED on the pre-fix compiler: the literal local kept its Borrowed
// classification, so the store was rejected with §28.3's "owned value in `a`
// would be dropped here without disposal".
BEZEL_TEST(ownership_collection_literal_owned_move_8498,
           borrow_element_literal_reassigned_spec_28_7) {
    auto r = runAotChecked(program(
        "interface IRank method Rank(): int; end IRank; "
        "class Pt: IRank "
        "  public v: int; "
        "  public constructor(v: int) this.v := v; end constructor; "
        "  public method Rank(): int return v; end Rank; "
        "end Pt; "
        "class Box "
        "  public owned f: Pt?; "
        "  public constructor() this.f := null; end constructor; "
        "end Box; ",
        "",
        "    var i := 0; var acc := 0; "
        "    while i < 200 do "
        "      var b := new Box(); "
        "      b.f := new Pt(3); "
        "      var a: Array<IRank> := [b.f!]; "
        "      a := new Array<IRank>(); "
        "      acc := acc + a.Count + 1; "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine(acc); "
        "    return 0; "));
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("200\n"));
}
