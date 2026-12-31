// `v with (Item := y)` kept the borrow sources of `v` after its only borrowing
// component was replaced, so a consume of the old source was refused.
//
// §9.5: "`with` produces a copy with the named fields replaced"; "All other
// fields keep their values from the source record". §9.7 (v0.387) reads the
// value a record local holds with one source set, so a copy that keeps any
// component that can hold a borrow keeps the whole set.
#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {

std::string program(const std::string& body) {
    return R"(module M;
public class Q
  public N: int;
  public constructor(n: int) N := n; end constructor;
end Q;
public record View(Item: Q, Tag: int);
public record Two(A: Q, B: Q, Tag: int);
public record Opt(Item: Q?, Name: string);
public record Gen<T>(V: T, Tag: int);
public record Mix<T>(Item: Q, K: T, At: DateTime, R: Range<int>, C: [2]int);
public record Body
  public Item: Q;
  public Tag: int;
  public constructor(q: Q, t: int) Item := q; Tag := t; end constructor;
end Body;
public class Program
  static method Eat(owned q: Q): int => q.N;
)" + body + R"(
end Program;
)";
}

}  // namespace

BEZEL_TEST(with_replaces_every_borrow, copy_keeps_no_replaced_source_spec_9_5) {
    const auto r = runAotChecked(program(R"(
  static method One(y: Q): int
    var x := new Q(1);
    var v := new View(x, 3);
    var w := v with (Item := y);
    var n := Eat(move x);
    return n + w.Item.N;
  end One;
  static method Both(y: Q): int
    var x := new Q(1);
    var v := new Two(x, x, 3);
    var w := v with (A := y, B := y);
    var n := Eat(move x);
    return n + w.A.N + w.B.N;
  end Both;
  static method Null(y: Q): int
    var x := new Q(1);
    var v := new Opt(x, "ab");
    var w := v with (Item := null);
    var n := Eat(move x);
    return n + w.Name.Length;
  end Null;
  static method Generic(y: Q): int
    var x := new Q(1);
    var v := new Gen<Q>(x, 3);
    var w := v with (V := y);
    var n := Eat(move x);
    return n + w.V.N;
  end Generic;
  static method Arm(y: Q, t: bool): int
    var x := new Q(1);
    var v := new Body(x, 3);
    var w := (if t then v with (Item := y) else new Body(y, 1));
    var n := Eat(move x);
    return n + w.Item.N;
  end Arm;
  static method Rest(y: Q): int
    var x := new Q(1);
    var v := new Mix<int>(x, 3, new DateTime(2026, 1, 2), 0..<3, [5, 6]);
    var w := v with (Item := y);
    var n := Eat(move x);
    return n + w.Item.N + w.K + w.C[1];
  end Rest;
  public static method Main(): int
    using var y := new Q(4);
    Console.WriteLine(
        $"{One(y)} {Both(y)} {Null(y)} {Generic(y)} {Arm(y, true)} {Rest(y)}");
    return 0;
  end Main;)"));
    BEZEL_EXPECT_EQ(r.stdoutText, "5 9 3 5 5 14\n");
}
