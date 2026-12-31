// Ownership: the arms of a conditional, a `??` or a `case` whose type is an
// `IEnumerable<T>` (§36.4, §19.2, §20, v0.387). A call mints its result (§36.6),
// so an arm that calls is owned. Beside an arm that lends, the arms do not meet.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

namespace {

bool refused(const std::string& statement, const char* needle) {
    const auto r = bezel::test::runAot(
        "module M;\n"
        "public class Program\n"
        "  static method Fresh(): IEnumerable<int>\n"
        "    yield return 1; yield return 2;\n"
        "  end Fresh;\n"
        "  static method Sum(e: IEnumerable<int>): int\n"
        "    var t := 0;\n"
        "    for var x in e do t := t + x; end;\n"
        "    return t;\n"
        "  end Sum;\n"
        "  static method Go(e: IEnumerable<int>, n: IEnumerable<int>?, k: int): int\n"
        "    var t := 0;\n"
        "    " + statement + "\n"
        "    return t;\n"
        "  end Go;\n"
        "  public static method Main()\n"
        "    using var a := new Array<int>(); a.Add(3);\n"
        "    Console.WriteLine(Program.Go(a, a, 1));\n"
        "  end Main;\n"
        "end Program;\n");
    return bezel::test::failedAtCompileTimeWithRealLocation(r) &&
           bezel::test::diagnosticMessageContains(r, needle);
}

const char* const kArms = "mix an owned value with a borrow";

}  // namespace

BEZEL_TEST(IterableArmMeetSpec_36_4, conditional_in_a_for) {
    BEZEL_EXPECT_TRUE(refused(
        "for var x in (if k = 1 then e else Fresh()) do t := t + x; end;", kArms));
}

BEZEL_TEST(IterableArmMeetSpec_36_4, conditional_in_a_declaration) {
    BEZEL_EXPECT_TRUE(refused(
        "var s := (if k = 1 then e else Fresh()); t := Sum(s);", kArms));
}

BEZEL_TEST(IterableArmMeetSpec_36_4, conditional_argument) {
    BEZEL_EXPECT_TRUE(refused("t := Sum((if k = 1 then Fresh() else e));", kArms));
}

BEZEL_TEST(IterableArmMeetSpec_36_4, null_coalescing_argument) {
    BEZEL_EXPECT_TRUE(refused("t := Sum(n ?? Fresh());", kArms));
}

BEZEL_TEST(IterableArmMeetSpec_36_4, case_arms) {
    BEZEL_EXPECT_TRUE(refused(
        "t := Sum((case k of 0 => e, 1 => Fresh(), _ => e));", kArms));
}

BEZEL_TEST(IterableArmMeetSpec_36_4, this_beside_a_call) {
    for (const std::string arm : {"this", "(if k = 2 then this else this)"}) {
        const auto r = bezel::test::runAot(R"BZ(module M;
import System;
import System.Collections.Generic;
public class Bag : IEnumerable<int>
  public method GetEnumerator(): IEnumerator<int>
    yield return 4;
  end GetEnumerator;
  static method Fresh(): IEnumerable<int>
    yield return 1;
  end Fresh;
  static method Sum(e: IEnumerable<int>): int
    var t := 0;
    for var x in e do t := t + x; end;
    return t;
  end Sum;
  public method Go(k: int): int => Sum((if k = 1 then )BZ" + arm + R"BZ( else Fresh()));
end Bag;
public class Program
  public static method Main()
    using var b := new Bag();
    Console.WriteLine(b.Go(1));
  end Main;
end Program;
)BZ");
        BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
        BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kArms));
    }
}

BEZEL_TEST(IterableArmMeetSpec_36_4, imported_property_beside_a_call) {
    const auto r = bezel::test::runAotModules({{"Lib", R"BZ(module Lib;
import System;
import System.Collections.Generic;
public class Keeper
  private owned _a: Array<int> := new Array<int>();
  public property Kept: IEnumerable<int> => _a;
end Keeper;
)BZ"},
                                               {"M", R"BZ(module M;
import System;
import System.Collections.Generic;
import Lib;
public class Program
  static method Fresh(): IEnumerable<int>
    yield return 1;
  end Fresh;
  static method Sum(e: IEnumerable<int>): int
    var t := 0;
    for var x in e do t := t + x; end;
    return t;
  end Sum;
  static method Go(h: Keeper, k: int): int => Sum((if k = 1 then h.Kept else Fresh()));
  public static method Main()
    using var h := new Keeper();
    Console.WriteLine(Go(h, 1));
  end Main;
end Program;
)BZ"}},
                                              "M");;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kArms));
}

// The parser gives a `??` no position of its own.
BEZEL_TEST(IterableArmMeetSpec_36_4, null_coalescing_arm_has_a_position) {
    BEZEL_EXPECT_TRUE(refused("t := Sum((if k = 1 then (n ?? e) else Fresh()));", kArms));
}

// Per §30.5, awaiting an `OwningTask<T>` transfers the result, so that arm is
// owned; awaiting a `Task<T>` lends it.
namespace {

std::string awaiting(const std::string& body) {
    return "module M;\n"
           "import System.Threading.Tasks;\n"
           "public class Program\n"
           "  static method Fresh(): IEnumerable<int>\n"
           "    yield return 1; yield return 2;\n"
           "  end Fresh;\n"
           "  static method Maybe(k: int): IEnumerable<int>? =>\n"
           "    (if k = 1 then Fresh() else null);\n"
           "  static async method Given(): OwningTask<IEnumerable<int>>\n"
           "    await Task.Delay(0); return Fresh();\n"
           "  end Given;\n"
           "  static method Sum(e: IEnumerable<int>): int\n"
           "    var t := 0;\n"
           "    for var x in e do t := t + x; end;\n"
           "    return t;\n"
           "  end Sum;\n"
           "  static async method Go(k: int, lent: Task<IEnumerable<int>>): Task<int>\n"
           "    " + body + "\n"
           "  end Go;\n"
           "  static async method Lent(): Task<IEnumerable<int>>\n"
           "    await Task.Delay(0); return Fresh();\n"
           "  end Lent;\n"
           "  public static async method Main(): Task\n"
           "    using var lent := Lent();\n"
           "    Console.WriteLine((await Go(1, lent)) + (await Go(2, lent)));\n"
           "  end Main;\n"
           "end Program;\n";
}

}  // namespace

BEZEL_TEST(IterableArmMeetSpec_36_4, await_of_an_owning_task_is_owned) {
    const auto r = bezel::test::runAot(awaiting(
        "return Sum((if k = 1 then await Given() else Fresh())) +\n"
        "           Sum(Maybe(k) ?? await Given());"));
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("12\n"));
}

BEZEL_TEST(IterableArmMeetSpec_36_4, await_operand_has_a_location) {
    const auto r = bezel::test::runAot(
        awaiting("return Sum(Maybe(k) ?? await lent);"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kArms));
}
