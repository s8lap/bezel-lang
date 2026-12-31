// fix #11621 (§38.1, v0.387): "the marker at a marker-free position: `return
// move x;` under an `owned` return, an expression body `=> move x` of a method,
// an operator or a lambda with such a return ... There is one spelling per
// site". The positions are K3.2's: an `owned` return, a mint-announcing one,
// and the result of an `async` body.
//
// Every row compiled before the fix. The admitting twins (`=> x`, a `move` out
// of a field, a `move` in an arm) are in the lane's corpus candidates.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

bool refusesMarker(const std::string& members, const char* needle,
                   const std::string& body = "") {
    auto r = runAot(R"(
module M;
class Item
  destructor
    Console.WriteLine("gone");
  end;
end Item;
class Program
)" + members + R"(
  static method Apply(scoped f: (owned Item) -> owned Item): owned Item => f(new Item());
  public static method Main()
)" + body + R"(
  end Main;
end Program;
)");
    return failedAtCompileTimeWithRealLocation(r) &&
           diagnosticMessageContains(r, needle);
}

constexpr const char* kArrow =
    "the `move` marker is redundant on an expression body — the owned return "
    "type already announces the ownership transfer; write `=> x` without `move`";
constexpr const char* kReturn =
    "the `move` marker is redundant on a `return` operand";

}  // namespace

BEZEL_TEST(redundant_marker_expression_body_11621, method_38_1) {
    BEZEL_EXPECT_TRUE(refusesMarker("static method P(owned x: Item): owned Item => move x;", kArrow));
    BEZEL_EXPECT_TRUE(refusesMarker("static method P(owned x: Item?): owned Item => move x!;", kArrow));
    BEZEL_EXPECT_TRUE(refusesMarker("static method P<T>(owned x: T): owned T => move x;", kArrow));
    BEZEL_EXPECT_TRUE(refusesMarker("static method P(owned x: Task): Task => move x;", kArrow));
}

BEZEL_TEST(redundant_marker_expression_body_11621, lambda_38_1) {
    BEZEL_EXPECT_TRUE(refusesMarker(
        "", kArrow, "var f: (owned Item) -> owned Item := lambda(owned x) => move x;"));
    BEZEL_EXPECT_TRUE(refusesMarker(
        "", kArrow, "using var r := Apply(lambda(owned x) => move x);"));
    BEZEL_EXPECT_TRUE(refusesMarker(
        "static method Make(): (owned Item) -> owned Item => lambda(owned x) => move x;", kArrow));
    BEZEL_EXPECT_TRUE(refusesMarker(
        "", kReturn,
        "using var r := Apply(lambda(owned x) => do return move x; end);"));
}

// The rest of K3.2: an iterable-family return, and an `async` body's result.
BEZEL_TEST(redundant_marker_expression_body_11621, announced_by_the_type_38_1) {
    BEZEL_EXPECT_TRUE(refusesMarker(
        "static method P(owned x: IEnumerable<int>): IEnumerable<int> return move x; end P;", kReturn));
    BEZEL_EXPECT_TRUE(refusesMarker(
        "static async method P(owned x: Item): Task<Item> return move x; end P;", kReturn));
    BEZEL_EXPECT_TRUE(refusesMarker(
        "static async method P(owned x: Item): OwningTask<Item> => move x;", kArrow));
    // `Object` is a class (§3.1).
    BEZEL_EXPECT_TRUE(refusesMarker(
        "static async method P(owned x: Object): Task<Object> return move x; end P;", kReturn));
}
