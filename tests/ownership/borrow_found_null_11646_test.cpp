// A borrow that a test found `null` freezes nothing (narrow #11646).
//
// `var old := k.Kept; if old <> null then return false; end; Take(move k); return old =
// null;` was refused: "the borrow held by `old` is still live". §39.3 *A borrow found
// `null`* (v0.390): on the outcome of a null test where it is `null`, a borrow held by a
// stable local "refers to no value and has no source". "No rule of this section rejects
// it, and the borrow freezes nothing". "Where paths join, the borrow has the sources that
// it has on any of them", and the fact "lasts until the local is assigned again".
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::wrongRuns;

namespace {

std::string program(const std::string& body) {
    return R"(module M;
import System;
public class Item
  public N: int;
  public constructor(n: int) N := n; end constructor;
end Item;
public class Keeper
  public owned Kept: Item? := null;
  public owned Other: Item := new Item(3);
  public method Look(out r: Item?) r := Other; end Look;
end Keeper;
public class Program
  static method Take(owned k: Keeper): int => 4;
  static method Go(): int
    var k := new Keeper();
    )" + body + R"(
  end Go;
  public static method Main(): int
    Console.WriteLine(Go());
    return 0;
  end Main;
end Program;
)";
}

const std::string kFound =
    "var old := k.Kept; if old <> null then k.Dispose(); return 0; end; ";

}  // namespace

// Each program is refused without the fix, in the main pass, and runs clean.
BEZEL_TEST(borrow_found_null_11646, freezes_nothing_spec_39_3) {
    BEZEL_EXPECT_EQ(
        wrongRuns(
            {{"the other outcome returns, then a transfer",
              program(kFound + "var n := Take(move k); return (if old = null then n else 9);"),
              "4\n"},
             {"in the arm, with `null` on the left",
              program("var old := k.Kept; if null = old then var n := Take(move k); return "
                      "(if old = null then n else 9); end; k.Dispose(); return 0;"),
              "4\n"},
             {"an overwrite of the owner",
              program(kFound + "k := new Keeper(); var n := k.Other.N; k.Dispose(); return "
                               "(if old = null then n else 9);"),
              "3\n"},
             {"an explicit disposal of the owner",
              program(kFound + "k.Dispose(); return (if old = null then 5 else 9);"), "5\n"}}),
        std::string());
}

// CONTROL (green before the fix). The fact ends where paths join and where the local is
// assigned again. Red under a fix that lets a null test end the borrow for good.
BEZEL_TEST(borrow_found_null_11646, sources_come_back_spec_39_3) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"the two outcomes meet",
              program("k.Kept := new Item(8); var old := k.Kept; var n := 0; if old = null "
                      "then n := 1; end; n := n + Take(move k); return (if old <> null then "
                      "old.N else n);")},
             {"assigned again",
              program(kFound + "old := k.Other; var n := Take(move k); return n + old.N;")}},
            "cannot consume `k` here: the borrow held by `old` is still live"),
        std::string());
}
