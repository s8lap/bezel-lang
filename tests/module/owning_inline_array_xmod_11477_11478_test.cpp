// #11477 / #11478 across a module boundary: the imported class's constructor
// takes the two objects into its slots, and the importer's read of the field
// lends them (§15.1.1, §15.3, §2.8.3 rule 4, v0.377).

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::ModuleSource;
using bezel::test::runAotModules;

BEZEL_TEST(owning_inline_array_xmod_11477_11478, imported_holder_disposes_each_slot_once) {
    const auto r = runAotModules(
        {ModuleSource{"Lib", R"BZL(module Lib;
import System;
public class Log
  public static Live: int := 0;
end Log;
public class Item
  public N: int := 0;
  public constructor(n: int) N := n; Log.Live := Log.Live + 1; end constructor;
  destructor Log.Live := Log.Live - 1; N := -1000; end destructor;
end Item;
public class H
  public O: [2 owned]Item;
  public constructor(a: owned Item, b: owned Item) O := [a, b]; end constructor;
end H;
)BZL"},
         ModuleSource{"App", R"BZL(module App;
import System;
import Lib;
public class Program
  static method Turn(): int
    using var c := new H(new Item(1), new Item(2));
    var q := c.O;
    return q[0].N + q[1].N;
  end Turn;
  public static method Main(): int
    var s := 0;
    for var i in 0..<200 do s := s + Program.Turn(); end;
    Console.WriteLine($"{s} {Log.Live}");
    return 0;
  end Main;
end Program;
)BZL"}},
        "App");
    BEZEL_EXPECT_EQ(r.ran ? r.stdoutText : std::string("<did not run>"),
                    "600 0\n");
}
