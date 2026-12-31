// A `:=` of a borrow-bearing record local whose value reads the local itself lost
// a borrow source, so the consume of that source was admitted and the local read
// freed memory. §9.5 (v0.387): a `with` copy keeps the fields that it does not name.
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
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
public choice Pick One(Item: Q), Nil; end Pick;
public class Program
  static method Eat(owned q: Q): int => q.N;
  static method Mk(q: Q): View => new View(q, 1);
  static method Go(c: bool, y: Q, p: Two): int
    var x := new Q(1); var v := new View(y, 3); var w := new View(x, 4);
    var t := new Two(x, x, 5); var k := Pick.One(y); var a: [2]Q := [y, y];
)" + body + R"(
  end Go;
  public static method Main(): int
    using var y := new Q(4);
    Console.WriteLine(Go(true, y, new Two(y, y, 1)));
    return 0;
  end Main;
end Program;
)";
}

std::string reads(const std::string& stores, const std::string& use) {
    return program("    " + stores + "\n    var n := Eat(move x); return n + " + use + ";");
}

}  // namespace

BEZEL_TEST(reassigned_borrow_record, store_of_its_own_copy_keeps_the_old_sources_spec_9_5) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"local", reads("t := t with (A := y);", "t.B.N")},
             {"chain", reads("t := t with (Tag := 6) with (A := y);", "t.B.N")},
             {"arm", reads("t := (if c then t with (A := y) else t);", "t.B.N")},
             {"parameter", reads("p := new Two(x, x, 1); p := p with (A := y);", "p.B.N")}},
            "cannot consume `x` here"),
        std::string());
}

// A store at the depth of the declaration retires what the local held, in a nested
// block as in the method's body.
BEZEL_TEST(reassigned_borrow_record, store_in_the_block_of_the_local_retires_spec_39_2) {
    const auto r = runAotChecked(program(R"(    var n := 0;
    for var i in 0..<3 do
      var z := new Q(i); var u := new Two(z, z, 1);
      n := n + u.B.N;
      u := u with (A := y, B := y);
      n := n + Eat(move z) + u.A.N;
    end;
    return n + Eat(move x);)"));
    BEZEL_EXPECT_EQ(r.stdoutText, "19\n");
}
