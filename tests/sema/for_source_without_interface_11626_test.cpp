// #11626 — §29.1, v0.387: "`for` operates on any value whose type implements
// `IEnumerable<T>`. The protocol is interface-based; there is no duck-typing
// fallback." A class with a public `GetEnumerator` that lists no such interface
// was iterated.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

namespace {

// `loop` over the class that `declaration` names; true where the loop is refused
// for the missing interface.
bool refused(const std::string& declaration, const std::string& loop) {
    const auto r = bezel::test::runAot(
        "module M;\n" + declaration +
        "public class Program\n"
        "  public static method Main()\n"
        "    " + loop + "\n"
        "  end Main;\n"
        "end Program;\n");
    return bezel::test::failedAtCompileTimeWithRealLocation(r) &&
           bezel::test::diagnosticMessageContains(
               r, "does not implement `IEnumerable<T>`");
}

const std::string kCounter =
    "public class Counter: IEnumerator<int>\n"
    "  private _i: int := -1;\n"
    "  public method MoveNext(): bool\n"
    "    _i := _i + 1;\n"
    "    return _i < 2;\n"
    "  end MoveNext;\n"
    "  public property Current: int => _i;\n"
    "end Counter;\n";

const std::string kGet =
    "  public method GetEnumerator(): owned IEnumerator<int> => new Counter();\n";

}  // namespace

BEZEL_TEST(for_source_without_interface_11626, class_with_get_enumerator_29_1) {
    const std::string bag = kCounter + "public class Bag\n" + kGet + "end Bag;\n";
    BEZEL_EXPECT_TRUE(refused(bag, "for var x in new Bag() do Console.WriteLine(x); end;"));
    BEZEL_EXPECT_TRUE(refused(
        bag, "using var b := new Bag(); for var x in b do Console.WriteLine(x); end;"));
    BEZEL_EXPECT_TRUE(refused(
        kCounter + "public class Bag<T>\n" + kGet + "end Bag;\n",
        "for var x in new Bag<int>() do Console.WriteLine(x); end;"));
}

BEZEL_TEST(for_source_without_interface_11626, class_that_lists_only_ienumerator_29_1) {
    BEZEL_EXPECT_TRUE(refused(
        "public class CountUp: IEnumerator<int>\n"
        "  private _i: int := -1;\n"
        "  public method GetEnumerator(): CountUp => this;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i < 2;\n"
        "  end MoveNext;\n"
        "  public property Current: int => _i;\n"
        "end CountUp;\n",
        "using var c := new CountUp(); for var x in c do Console.WriteLine(x); end;"));
}

BEZEL_TEST(for_source_without_interface_11626, inherited_and_interface_member_29_1) {
    BEZEL_EXPECT_TRUE(refused(
        kCounter + "public class Base\n" + kGet + "end Base;\n" +
            "public class Bag: Base\nend Bag;\n",
        "for var x in new Bag() do Console.WriteLine(x); end;"));
    BEZEL_EXPECT_TRUE(refused(
        kCounter + "public interface ISource\n"
            "  method GetEnumerator(): owned IEnumerator<int>;\n"
            "end ISource;\n"
            "public class Bag: ISource\n" + kGet + "end Bag;\n",
        "for var x in new Bag() do Console.WriteLine(x); end;"));
}
