// Spec-derived regression tests for issue #10750: which captured local is an
// OWNED binding inside a closure.
//
// §28.3 *Captured owned bindings* (v0.365): "An owned local is, for this rule,
// one that its declaring body gives an owned value anywhere: by its
// initializer, by any assignment (*Adoption* above), as an `out owned`
// recipient, as an owned iteration variable (§29.2), or as an owning-match arm
// binding (§35.5), whether before or after the closure is formed. The closure
// can run at any point after its formation, so the test does not follow the
// flow. Inside the closure, a `ref` or `out` argument that names the binding
// counts as an assignment to it." Inside a closure "assignment to it, a marked
// transfer from it, an explicit `Dispose()` or discard of it, and every other
// owned-consuming use of it are compile errors".
//
// The check asked the binding's dataflow state where the closure is FORMED, so
// a local that adopts its instance later was not an owned binding there. The
// issue's program compiled, and the closure's `o := 4` displaced the adopted
// instance without disposing it (3200 B in 200 allocations under ASan); row 5
// was a heap-use-after-free. Every row compiled on the base.
//
// per §28.3, §28.8.1, §17.8 (v0.365)

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// `body` is the body of `Work`.
std::string program(const std::string& body) {
    return std::string(R"(
module M;
import System;
import System.Collections;
public class Item
  public V: int;
  public constructor(v: int) V := v; end constructor;
end Item;
public class Program
  public static method Fill(out owned x: Item?) x := new Item(7); end Fill;
  public static method Set(ref x: Item?, b: Item) x := b; end Set;
  public static method Eat(owned x: Item) => x.Dispose();
  public static method Work(k: int): int
)") + body + R"(
    return k;
  end Work;
  public static method Main(): int => Program.Work(1);
end Program;
)";
}

void expectRejected(const std::string& src, const char* verb,
                    const char* name) {
    const auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, (std::string("cannot ") + verb + " captured owned binding `" + name +
            "` inside a closure")
               .c_str()));
}

}  // namespace

// ROW 1 — the issue's program: the body makes `o` owned after the closure is
// formed. The note names that store.
BEZEL_TEST(captured_local_owned_by_body_10750,
           issue_repro_box_written_over_later_adopted_instance_spec_28_3) {
    const auto r = runAot(R"(
module PP;
import System;
public class Foo
  public V: int;
  public static D: int := 0;
  public constructor(v: int) V := v; end constructor;
  destructor
    Foo.D := Foo.D + 1;
  end destructor;
end Foo;
public class Program
  public static method Boom(k: int): int
    if k > 1000 then throw new InvalidOperationException("x"); end if;
    return k;
  end Boom;
  public static method Work(b: Foo, k: int): int
    var o: Object? := 3;
    var f := lambda() => do o := 4; end;
    o := new Foo(k);
    f();
    return k;
  end Work;
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var b := new Foo(k);
      try
        var kk := k;
        if k mod 2 = 1 then kk := k + 2000; end if;
        n := n + Work(b, kk);
      catch ex: InvalidOperationException =>
        n := n + 1;
      end;
      n := n + b.V;
    end for;
    Console.WriteLine(Foo.D);
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, ":19:29: cannot assign to captured owned binding `o` inside a closure"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, ":20:5: `o` is given an owned value here"));
}

// ROW 2 — owned as an `out owned` recipient, after the closure is formed.
BEZEL_TEST(captured_local_owned_by_body_10750,
           later_out_owned_recipient_assigned_in_closure_spec_28_3) {
    expectRejected(program(R"(
    var o: Item? := null;
    var f := lambda() => do o := null; end;
    Program.Fill(out o);
    f();)"), "assign to", "o");
}

// ROW 3 — owned by a collection literal, whose type is its target's (§15.4).
BEZEL_TEST(captured_local_owned_by_body_10750,
           later_collection_literal_assigned_in_closure_spec_28_3) {
    expectRejected(program(R"(
    var a: Array<int>? := null;
    var f := lambda() => do a := null; end;
    a := [1, 2];
    f();)"), "assign to", "a");
}

// ROW 4 — the owned value is gone again before the closure is formed.
BEZEL_TEST(captured_local_owned_by_body_10750,
           owned_then_disposed_before_the_closure_spec_28_3) {
    expectRejected(program(R"(
    var o: Item? := new Item(k);
    o?.Dispose();
    o := null;
    var f := lambda() => do o := null; end;
    f();)"), "assign to", "o");
}

// ROW 5 — a `ref` argument naming the binding is an assignment to it.
BEZEL_TEST(captured_local_owned_by_body_10750,
           later_owned_local_as_ref_argument_in_closure_spec_28_3) {
    expectRejected(program(R"(
    var b := new Item(1);
    var o: Item? := null;
    var f := lambda() => do Program.Set(ref o, b); end;
    o := new Item(k);
    f();)"), "assign to", "o");
}

// ROW 6 — the declaring body is itself a lambda's.
BEZEL_TEST(captured_local_owned_by_body_10750,
           later_owned_local_of_enclosing_lambda_spec_28_3) {
    expectRejected(program(R"(
    var g := lambda() => do
      var o: Item? := null;
      var f := lambda() => do o := null; end;
      o := new Item(k);
      f();
    end;
    g();)"), "assign to", "o");
}

// ROW 7 — the consuming uses of a local that is owned later.
BEZEL_TEST(captured_local_owned_by_body_10750,
           later_owned_local_consumed_in_closure_spec_28_3) {
    const auto shape = [](const std::string& use) {
        return program("    var o: Item? := null;\n    var f := lambda() => do " +
                       use + " end;\n    o := new Item(k);\n    f();\n");
    };
    expectRejected(shape("o?.Dispose();"), "dispose", "o");
    expectRejected(shape("Program.Eat(move o!);"), "transfer", "o");
    expectRejected(shape("_ := o;"), "discard", "o");
}

// ROW 8 — spellings of a consuming use that name the binding through `!`
// (§17.8 classifies `x!` as `x`), `?.` or the `owned` marker, over a local
// that is owned from its declaration.
BEZEL_TEST(captured_local_owned_by_body_10750,
           owned_local_consumed_through_bang_or_marker_in_closure_spec_28_3) {
    const auto shape = [](const std::string& use) {
        return program("    var o: Item? := new Item(k);\n    var f := lambda() => do " +
                       use + " end;\n    f();\n");
    };
    expectRejected(shape("o!.Dispose();"), "dispose", "o");
    expectRejected(shape("o?.Dispose();"), "dispose", "o");
    expectRejected(shape("Program.Eat(move o!);"), "transfer", "o");
    expectRejected(shape("var y := owned o;"), "transfer", "o");
}

// ROW 9 — a move-only local is owned from its declaration (§15.3, §28.9).
BEZEL_TEST(captured_local_owned_by_body_10750,
           move_only_local_assigned_in_closure_spec_28_3) {
    expectRejected(program(R"(
    var xs: [2 owned]Item? := [null, null];
    var f := lambda() => do xs := [new Item(1), null]; end;
    f();)"), "assign to", "xs");
}
