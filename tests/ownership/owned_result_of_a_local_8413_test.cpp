// Issue #8413 — `return b.Build();` was refused as "borrow returned from `b`"
// although `Build` declares an `owned` return.
//
// §36.5, row 1: the result of a call that declares an `owned` return is owned. It
// borrows from no source of the call, so its receiver may end with the method.

#include <string>
#include <utility>
#include <vector>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

BEZEL_TEST(owned_result_of_a_local_8413, returned_from_a_method_spec_36_5) {
    const std::vector<std::pair<std::string, std::string>> values = {
        {"method", "b.Build()"},
        {"extension method", "b.Ext()"},
        {"pop", "b.Docs.PopLast()"},
        {"`??`", "b.Maybe() ?? b.Build()"},
        {"`if`", "(if c then new Doc() else b.Build())"},
        {"`case`", "(case c of true => b.Build(), _ => new Doc())"},
    };
    std::string wrong;
    for (const auto& [label, value] : values) {
        const auto r = runAotChecked(R"(module M;
import System;
import System.Collections.Generic;
public class Doc public N: int := 3; end Doc;
public class Builder
  public owned Docs: OwningArray<Doc> := new OwningArray<Doc>();
  public constructor() Docs.Add(new Doc()); end constructor;
  public method Build(): owned Doc => new Doc();
  public method Maybe(): owned Doc? => null;
end Builder;
extension Builder
  public method Ext(): owned Doc => new Doc();
end extension;
public class Program
  static method Plain(c: bool): owned Doc
    var b := new Builder();
    return )" + value + R"(;
  end Plain;
  static method Using(c: bool): owned Doc
    using var b := new Builder();
    return )" + value + R"(;
  end Using;
  public static method Main(): int
    using var p := Plain(true);
    using var q := Using(false);
    Console.WriteLine(p.N + q.N);
    return 0;
  end Main;
end Program;
)");
        if (!r.ran || r.exitCode != 0 || r.stdoutText != "6\n") wrong += label + "; ";
    }
    BEZEL_EXPECT_EQ(wrong, std::string());
}
