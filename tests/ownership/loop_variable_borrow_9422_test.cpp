// Issues #9422 and #11399 — a loop variable lent its element with no source: a
// borrow of it was stored past the collection, or past the enumerator that owns it.
//
// §38.2: the default iteration yields a borrow of the element; §41.1 names its
// source (the owning collection, else the element's original holder). §29.2: an
// iterator that yields a fresh owned value keeps it until the next step.
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& body, const std::string& members = "") {
    return R"(module M;
import System;
public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  public method Get(): int => N;
  public method Me(): R => this;
  destructor N := -9; end destructor;
end R;
)" + members + R"(
public class Program
  public static method Main(): int
    )" + body + R"(
    return 0;
  end Main;
end Program;
)";
}

// Declares `F.Gen`, whose enumerator owns the elements.
const std::string gen =
    "public class F public static method Gen(): IEnumerable<R> "
    "yield return new R(5); end Gen; end F;";

}  // namespace

BEZEL_TEST(loop_variable_borrow_9422,
           element_of_an_owning_collection_is_refused_past_it_spec_38_2) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"assigned",
              program("var k: R? := null; do var xs := new OwningArray<R>(); "
                      "xs.Add(new R(1)); for var d in xs do k := d; end; end; "
                      "Console.WriteLine(k!.N);")},
             {"receiver of a borrowing call",
              program("var k: R? := null; do var xs := new OwningArray<R>(); "
                      "xs.Add(new R(1)); for var d in xs do k := d.Me(); end; "
                      "end; Console.WriteLine(k!.N);")},
             {"through a local",
              program("var k: R? := null; do var xs := new OwningArray<R>(); "
                      "xs.Add(new R(1)); for var d in xs do var e := d; k := e; "
                      "end; end; Console.WriteLine(k!.N);")},
             {"method reference",
              program("var f: () -> int := lambda() => 1; do var xs := new "
                      "OwningArray<R>(); xs.Add(new R(1)); for var d in xs do f "
                      ":= d.Get; end; end; Console.WriteLine(f());")}},
            "would outlive its source `xs`"),
        std::string{});
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"captured",
              program("var f: () -> int := lambda() => 1; do var xs := new "
                      "OwningArray<R>(); xs.Add(new R(1)); for var d in xs do f "
                      ":= lambda() => d.N; end; end; Console.WriteLine(f());")}},
            "closure capturing `xs` is assigned to `f`, which outlives it"),
        std::string{});
}

BEZEL_TEST(loop_variable_borrow_9422,
           element_of_a_borrowing_collection_is_refused_past_its_holder_spec_41_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"assigned",
              program("var k: R? := null; do using var a := new R(4); var xs := "
                      "new Array<R>(); xs.Add(a); for var d in xs do k := d; "
                      "end; end; Console.WriteLine(k!.N);")}},
            "would outlive its source `a`"),
        std::string{});
}

BEZEL_TEST(loop_variable_borrow_9422,
           element_the_enumerator_owns_is_refused_past_its_iteration_spec_29_2) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"assigned",
              program("var k: R? := null; for var d in F.Gen() do k := d; end; "
                      "Console.WriteLine(k!.N);", gen)},
             {"sequence in a local",
              program("var g := F.Gen(); var k: R? := null; for var d in g do k "
                      ":= d; end; Console.WriteLine(k!.N);", gen)}},
            "would outlive its source `d`"),
        std::string{});
}

BEZEL_TEST(loop_variable_borrow_9422,
           element_the_enumerator_owns_is_not_kept_by_a_collection_spec_29_2) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"added",
              program("var ws := new Array<R>(); for var g in F.Gen() do "
                      "ws.Add(g); end; Console.WriteLine(ws[0].N);", gen)}},
            "borrow of `g` passed to `.Add(...)` on `ws` would outlive its source"),
        std::string{});
}
