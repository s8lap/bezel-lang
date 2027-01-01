// Issue #11644 — what `??=` takes from its right side.
//
// §7.7 *Ownership of `??=`* (the owner's ruling on the issue): "The right side of `x ??= e`
// stands where the right side of `x := e` stands, and is no operand of `??`. … At an `owned`
// field, an owning slot or a `set(owned)` accessor, the store transfers without a marker. After
// `k.F ??= y;` the owned local `y` is consumed on one path and kept on the other, so it is
// maybe-consumed: a later read is an error, and at the end of its scope it is disposed only
// where it was not stored. `k.F ??= move y;` has a redundant marker and is an error … At a
// local … Where `z` holds an owned value, `z ??= move y;` transfers and `z ??= y;` is an error,
// since `y` without the marker is a borrow. A `y` of a move-only type takes no marker there …
// Over a target of non-nullable type nothing is ever stored, and `y` keeps its state."
#include <string>
#include <vector>

#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::AcceptedProgram;
using bezel::test::notRefused;
using bezel::test::wrongRuns;

namespace {

// Every body runs 50 times with a target that is null and 50 times with one that is not, and
// every object that was made is disposed once. `May(c, n)` is null where `c` is false.
std::string program(const std::string& body, const std::string& members = "") {
    return R"(module M;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public class Count
  public static Made: int := 0;
  public static Dead: int := 0;
end Count;
public class Item
  public N: int;
  public constructor(n: int) N := n; Count.Made := Count.Made + 1; end constructor;
  destructor N := -9; Count.Dead := Count.Dead + 1; end destructor;
end Item;
public choice Slot
  Empty,
  Has(owned It: Item);
end Slot;
public class Base
  public owned Inherited: Item? := null;
end Base;
public class Box: Base
  public owned F: Item? := null;
  public owned Must: Item := new Item(70);
  public owned List: OwningArray<Item>? := null;
  public owned S: Slot? := null;
  public owned Items: OwningArray<Item?> := [null];
  public Slots: [2 owned]Item?;
  private owned _p: Item? := null;
  public property P: Item? get => _p; set(owned) => _p := value; end P;
  public property [k: string]: Item? get => _p; set(owned) => _p := value; end;
  public method Put(owned x: Item) F ??= x; end Put;
end Box;
public class Program
  static method May(c: bool, n: int): owned Item? => (if c then new Item(n) else null);
  static method Eat(owned x: Item) => x.Dispose();
  )" + members + R"(
  static method Run(full: bool, k: Box): int
    )" + body + R"(
  end Run;
  public static method Main()
    var sum := 0;
    for var i in 1..100 do using var k := new Box(); sum := sum + Run(i mod 2 = 1, k); end;
    Console.WriteLine($"{sum} {Count.Made - Count.Dead}");
  end Main;
end Program;
)";
}

// The sum over 50 stored 2s and 50 kept 1s.
const std::string storedOrKept = "150 0\n";

std::string intoPlace(const std::string& place) {
    return program("if full then " + place + " := new Item(1); end; var y := new Item(2); " +
                   place + " ??= y; return " + place + "!.N;");
}

}  // namespace

BEZEL_TEST(coalesce_assign_ownership_11644, owner_is_disposed_where_it_was_not_stored_spec_7_7) {
    BEZEL_EXPECT_EQ(
        wrongRuns(
            {{"field", intoPlace("k.F"), storedOrKept},
             {"inherited field", intoPlace("k.Inherited"), storedOrKept},
             {"slot of an inline array", intoPlace("k.Slots[0]"), storedOrKept},
             {"property", intoPlace("k.P"), storedOrKept},
             {"indexer", intoPlace("k[\"a\"]"), storedOrKept},
             {"owned parameter",
              program("if full then k.F := new Item(1); end; k.Put(new Item(2)); return k.F!.N;"),
              storedOrKept},
             {"element of a literal",
              program("if full then k.List := [new Item(1)]; end; var y := new Item(2); "
                      "k.List ??= [y]; return k.List![0].N;"),
              storedOrKept},
             {"parameter as an element of a literal",
              program("if full then k.List := [new Item(1)]; end; Store(k, new Item(2)); "
                      "return k.List![0].N;",
                      "static method Store(k: Box, owned y: Item) k.List ??= [y]; end Store;"),
              storedOrKept},
             {"body of a lambda",
              program("if full then k.F := new Item(1); end; var f := lambda(owned y: Item) => do "
                      "k.F ??= y; end; f(new Item(2)); return k.F!.N;"),
              storedOrKept}}),
        std::string());
}

BEZEL_TEST(coalesce_assign_ownership_11644, owner_in_a_state_machine_is_disposed_once_spec_7_7) {
    BEZEL_EXPECT_EQ(
        wrongRuns(
            {{"local of an async method",
              program("if full then k.F := new Item(1); end; using var t := Store(k); t.Wait(); "
                      "return k.F!.N;",
                      "static async method Store(k: Box): Task var y := new Item(2); "
                      "await Task.Delay(0); k.F ??= y; "
                      "await Task.Delay(0); end Store;"),
              storedOrKept},
             {"parameter of an async method",
              program("if full then k.F := new Item(1); end; using var t := Store(k, new Item(2)); "
                      "t.Wait(); return k.F!.N;",
                      "static async method Store(k: Box, owned y: Item): Task "
                      "await Task.Delay(0); k.F ??= y; await Task.Delay(0); end Store;"),
              storedOrKept},
             {"element of a literal",
              program("if full then k.List := [new Item(1)]; end; "
                      "using var t := Store(k, new Item(2)); t.Wait(); return k.List![0].N;",
                      "static async method Store(k: Box, owned y: Item): Task "
                      "await Task.Delay(0); k.List ??= [y]; await Task.Delay(0); end Store;"),
              storedOrKept},
             {"parameter of an iterator",
              program("if full then k.F := new Item(1); end; for var n in Each(k, new Item(2)) do "
                      "if n > 2 then break; end; end; return k.F!.N;",
                      "static method Each(k: Box, owned y: Item): IEnumerable<int> "
                      "yield return 1; k.F ??= y; yield return 2; end Each;"),
              storedOrKept}}),
        std::string());
}

BEZEL_TEST(coalesce_assign_ownership_11644, move_only_value_moves_without_a_marker_spec_7_7) {
    BEZEL_EXPECT_EQ(
        wrongRuns({{"local",
                    program("var z: Slot? := (if full then Slot.Has(new Item(1)) else null); "
                            "var y := Slot.Has(new Item(2)); z ??= y; var n := 0; "
                            "case z of Has(var i) => n := i.N, _ => n := 9 end; return n;"),
                    storedOrKept},
                   {"field",
                    program("if full then k.S := Slot.Has(new Item(1)); end; "
                            "var y := Slot.Has(new Item(2)); k.S ??= y; var n := 0; "
                            "case k.S of Has(var i) => n := i.N, _ => n := 9 end; return n;"),
                    storedOrKept},
                   {"plain parameter",
                    program("if full then k.S := Slot.Has(new Item(1)); end; "
                            "Store(k, Slot.Has(new Item(2))); return (if full then 1 else 2);",
                            "static method Store(k: Box, s: Slot) k.S ??= s; end Store;"),
                    storedOrKept}}),
        std::string());
}

BEZEL_TEST(coalesce_assign_ownership_11644, literal_that_throws_disposes_elements_once_spec_7_7) {
    BEZEL_EXPECT_EQ(
        wrongRuns({{"second element throws",
                    program("if full then k.List := [new Item(1)]; end; var y := new Item(2); "
                            "try k.List ??= [y, new Item(Fail())]; "
                            "catch e: DivideByZeroException => return 2; end; return 1;",
                            "static method Fail(): int => 1 / (Count.Dead - Count.Dead);"),
                    storedOrKept}}),
        std::string());
}

BEZEL_TEST(coalesce_assign_ownership_11644, target_that_is_never_null_takes_nothing_spec_7_7) {
    BEZEL_EXPECT_EQ(
        wrongRuns({{"borrow at a field",
                    program("var y := new Item(2); var b := y; k.Must ??= b; "
                            "return b.N + y.N - k.Must.N + 69;"),
                    "300 0\n"},
                   {"move-only value",
                    program("var z := Slot.Has(new Item(1)); var y := Slot.Has(new Item(3)); "
                            "z ??= y; var n := 0; "
                            "case y of Has(var i) => n := i.N, _ => n := 9 end; return n;"),
                    "300 0\n"}}),
        std::string());
}

BEZEL_TEST(coalesce_assign_ownership_11644, read_after_the_store_is_refused_spec_7_7) {
    const auto after = [](const std::string& store) {
        return program("var y := new Item(2); " + store + " return y.N;");
    };
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"field", after("k.F ??= y;")},
             {"slot of an inline array", after("k.Slots[0] ??= y;")},
             {"element of an owning array", after("k.Items[0] ??= y;")},
             {"property", after("k.P ??= y;")},
             {"indexer", after("k[\"a\"] ??= y;")},
             {"element of a literal", after("k.List ??= [y];")},
             {"marked owner into a local", after("var z := May(full, 1); z ??= move y;")},
             {"in a lambda", program("var f := lambda(owned y: Item) => do k.F ??= y; "
                                     "Eat(new Item(y.N)); end; f(new Item(2)); return 0;")},
             {"in a loop", program("var y := new Item(2); for var i in 0..3 do k.F ??= y; end; "
                                   "return 0;")}},
            "maybe-consumed"),
        std::string());
}

BEZEL_TEST(coalesce_assign_ownership_11644, marker_follows_the_rule_of_an_assignment_spec_7_7) {
    BEZEL_EXPECT_EQ(
        notRefused({{"field", program("var y := new Item(2); k.F ??= move y; return 0;")}},
                   "marker is redundant"),
        std::string());
    BEZEL_EXPECT_EQ(
        notRefused({{"local", program("var z := May(full, 1); var y := new Item(2); z ??= y; "
                                      "return z!.N;")}},
                   "unmarked read of `y`"),
        std::string());
}

// §36.3, clause 4: "A maybe-consumed LHS … is an owned-state LHS whose displaced value exists
// on exactly the paths that did not consume it."
BEZEL_TEST(coalesce_assign_ownership_11644, later_assignment_disposes_what_is_left_spec_36_3) {
    const std::string fill = "if full then k.F := new Item(1); end; ";
    BEZEL_EXPECT_EQ(
        wrongRuns(
            {{"stored in a field",
              program(fill + "var y := new Item(2); k.F ??= y; y := new Item(3); "
                             "return k.F!.N + y.N - 3;"),
              storedOrKept},
             {"carried round a loop",
              program(fill + "var y := new Item(2); for var i in 0..3 do k.F ??= y; "
                             "y := new Item(3); end; return k.F!.N + y.N - 3;"),
              storedOrKept},
             {"parameter",
              program(fill + "return Store(k, new Item(2));",
                      "static method Store(k: Box, owned y: Item): int k.F ??= y; "
                      "y := new Item(3); return k.F!.N + y.N - 3; end Store;"),
              storedOrKept},
             {"parameter that nothing has taken",
              program("return Again(new Item(0), (if full then 1 else 2));",
                      "static method Again(owned y: Item, n: int): int y := new Item(y.N + n); "
                      "var held := y.N; y.Dispose(); return held; end Again;"),
              storedOrKept},
             {"string builder",
              program("var z: StringBuilder? := (if full then new StringBuilder() else null); "
                      "var y := new StringBuilder(); z ??= move y; y := new StringBuilder(); "
                      "y.Append((if full then \"a\" else \"ab\")); z!.Dispose(); "
                      "return y.ToString().Length;"),
              storedOrKept}}),
        std::string());
}

BEZEL_TEST(coalesce_assign_ownership_11644, kept_value_is_disposed_whatever_holds_it_spec_7_7) {
    BEZEL_EXPECT_EQ(
        wrongRuns(
            {{"variable of an `out` argument",
              program("if full then k.F := new Item(1); end; Make(out var y); k.F ??= y; "
                      "return k.F!.N;",
                      "static method Make(out owned x: Item) x := new Item(2); end Make;"),
              storedOrKept},
             {"parameter of a type parameter",
              program("using var z := Either<Item>(May(full, 1), new Item(2)); return z.N;",
                      "static method Either<T>(owned a: T?, owned b: T): owned T where T: class "
                      "a ??= move b; return a; end Either;"),
              storedOrKept},
             {"slot of a local inline array",
              program("var a: [2 owned]Item? := [null, null]; if full then a[0] := new Item(1); "
                      "end; var y := new Item(2); a[0] ??= y; return a[0]!.N;"),
              storedOrKept}}),
        std::string());
}

BEZEL_TEST(coalesce_assign_ownership_11644, what_an_assignment_refuses_is_refused_spec_7_7) {
    BEZEL_EXPECT_EQ(
        notRefused({{"choice read after its store",
                     program("return Store(k, Slot.Has(new Item(2)));",
                             "static method Store(k: Box, s: Slot): int k.S ??= s; var n := 0; "
                             "case s of Has(var i) => n := i.N, _ => n := 9 end; return n; "
                             "end Store;")}},
                   "maybe-consumed"),
        std::string());
    BEZEL_EXPECT_EQ(
        notRefused({{"owned value into a plain parameter",
                     program("return Store(null);",
                             "static method Store(x: Item?): int x ??= new Item(3); return x.N; "
                             "end Store;")}},
                   "is in the BORROWED state"),
        std::string());
    BEZEL_EXPECT_EQ(
        notRefused({{"owner read after a literal took it",
                     program("var xs: OwningArray<Item>? := null; var y := new Item(2); "
                             "xs ??= [y]; return y.N;")}},
                   "already moved out"),
        std::string());
}
