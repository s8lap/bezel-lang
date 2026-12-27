// Issue #8609 — `var x := s.Get();` over a `Shared<OwningArray<R>>` disposed the array at
// the end of `x`'s scope, and the shared cell disposed it again. Every element read of a
// value whose type is an owning collection did so, and so did a call of a function value.
//
// §36.6: only an `owned` return, a task or an iterable announces ownership. Any other
// class-typed result is a borrow, so its holder may not dispose it (§37.3).
#include <string>
#include <utility>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::notRefused;
using bezel::test::runAotChecked;

namespace {

std::string program(const std::string& body) {
    return R"(module M;
import System;
import System.Collections.Generic;
import System.Collections.Linq;
public class R public N: int; public constructor(n: int) N := n; end constructor; end R;
public class Box
  private owned items: OwningArray<R> := new OwningArray<R>();
  public method Items(): OwningArray<R> => items;
end Box;
public record Held(F: () -> OwningArray<R>);
public choice Slot One(f: () -> OwningArray<R>), Nil; end Slot;
public class Program
  public static method Make(): owned OwningArray<R>
    var made := new OwningArray<R>();
    made.Add(new R(1));
    return made;
  end Make;
  public static method Main(): int
    var sum := 0;
    for var i in 0..<50 do
      )" + body + R"(
    end;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(element_read_of_owning_collection_8609,
           element_read_lends_the_collection_spec_36_6) {
    std::string wrong;
    for (const std::string body :
         {"using var s := new Shared<OwningArray<R>>(Program.Make()); var x := s.Get(); "
          "sum := sum + x.Count;",
          "using var s := new Shared<Dictionary<int, R>>(new Dictionary<int, R>()); var x := "
          "s.Get(); sum := sum + x.Count + 1;",
          "using var a := new OwningArray<OwningArray<R>>(); a.Add(Program.Make()); var x := "
          "a.First(); x := a.Last(); const y := a.First(); sum := sum + x.Count + y.Count - 1;",
          "using var a := new OwningArray<OwningArray<R>>(); a.Add(Program.Make()); var x := "
          "a.FirstOrNull(); sum := sum + x!.Count;"}) {
        const auto r = runAotChecked(program(body));
        if (checkedToolchainSkipped(r) || r.exitCode != 0 || r.stdoutText != "50\n")
            wrong += body + " " + r.stdoutText + "; ";
    }
    BEZEL_EXPECT_EQ(wrong, std::string());
}

BEZEL_TEST(element_read_of_owning_collection_8609,
           function_value_without_owned_lends_its_result_spec_36_6) {
    std::string wrong;
    for (const std::string body :
         {"using var m := Program.Make(); var f: () -> OwningArray<R> := lambda() => m; var x "
          ":= f(); sum := sum + x.Count;",
          "using var m := Program.Make(); var f := lambda() => m; _ := f(); sum := sum + "
          "f().Count;",
          "using var b := new Box(); var f := b.Items; var x := f(); sum := sum + x.Count + 1;"}) {
        const auto r = runAotChecked(program(body));
        if (checkedToolchainSkipped(r) || r.exitCode != 0 || r.stdoutText != "50\n")
            wrong += body + " " + r.stdoutText + "; ";
    }
    BEZEL_EXPECT_EQ(wrong, std::string());
}

// The other side of the row above: at a slot without `owned` nobody would dispose what
// the lambda makes, so it may not make it (§36.6, *Concrete-slot function bodies*).
BEZEL_TEST(element_read_of_owning_collection_8609,
           lambda_with_a_fresh_result_is_refused_at_a_plain_slot_spec_36_6) {
    const std::string slots = "var fs := new Array<() -> OwningArray<R>>(); ";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"collection", program(slots + "fs.Add(lambda() => Program.Make());")},
             {"dictionary", program("var fs := new Dictionary<int, () -> OwningArray<R>>(); "
                                    "fs.Add(1, lambda() => Program.Make());")},
             {"record", program("var h := new Held(lambda() => Program.Make());")},
             {"choice", program("var c := Slot.One(lambda() => Program.Make());")},
             {"coalesce", program("var g: (() -> OwningArray<R>)? := null; "
                                  "var f := g ?? (lambda() => Program.Make());")},
             {"called in place", program("var x := (lambda(): OwningArray<R> => "
                                         "Program.Make())(); sum := sum + x.Count;")},
             {"arm", program("var f := (if i > 3 then lambda(): OwningArray<R> => "
                             "Program.Make() else null);")},
             {"returned by a lambda", program("var f := lambda() => (lambda(): "
                                              "OwningArray<R> => Program.Make());")}},
            "a lambda body's return path produces a fresh owned value"),
        std::string{});
}
