// Issue #11396 — `var f := o.J.Cts.Cancel; o.J.Cts := new Kk(); f();` was accepted: the
// method reference `f` holds the `Kk` that the store disposes, and its call read freed
// memory.
//
// §27.6 (v0.387): "For an instance method, the instance is captured at formation: by
// reference for class- or interface-typed receivers". §39.2 *Field paths* clause 4:
// "Paths go wherever sources go: into a re-borrow, a capture, a borrow-bearing value, a
// frame". So a method reference has its receiver's path, and the two checks over paths
// read it: *What a field path freezes* ("A binding may not be consumed at a frozen row of
// the consume table while a live local borrow has a source that begins with that
// binding") and §39.3 *Use after a certain end* ("a compile error where every source the
// borrow has on every path to the use is ended").
//
// The issue's own program overwrites the OWNER of the field the reference was read from
// (`o.J := new In();`). §39.3 clause 5 leaves that to run time, for a method reference as
// for a local borrow: "The disposal of an owner does not end the sources that lie below
// it, since its destructor may have moved those values out". It is not pinned here.
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& body) {
    return R"(module M;
import System;
public class Kk
  public N: int := 0;
  public method Cancel() N := N + 1; end Cancel;
end Kk;
public class In
  public owned Cts: Kk? := new Kk();
end In;
public class Ot
  public owned J: In := new In();
end Ot;
public class Program
  static method Eat(owned k: Kk) k.Dispose(); end Eat;
  public static method Main(): int
    using var o := new Ot();
    )" + body + R"(
    return 0;
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(method_reference_over_owned_field_11396,
           reference_is_used_after_its_receiver_ended_spec_39_3) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"field overwritten", program("var f := o.J.Cts!.Cancel; o.J.Cts := new Kk(); f();")},
             {"through a local",
              program("var k := o.J.Cts!; var f := k.Cancel; o.J.Cts := null; f();")},
             {"taker disposed",
              program("var f := o.J.Cts!.Cancel; var x := (move o.J.Cts)!; x.Dispose(); f();")}},
            "use of `f` after the value it borrows has ended: `o.J.Cts` was read at line"),
        std::string());
}

BEZEL_TEST(method_reference_over_owned_field_11396,
           receiver_of_a_live_reference_is_frozen_spec_39_2) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"transferred", program("var f := o.J.Cts!.Cancel; var x := (move o.J.Cts)!; "
                                     "Eat(move x); f();")},
             {"transferred directly",
              program("var f := o.J.Cts!.Cancel; Eat((move o.J.Cts)!); f();")}},
            "`f`, read from `o.J.Cts` at line"),
        std::string());
}
