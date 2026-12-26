// #11491 (§37.8, *Held while referenced*, v0.377): a slot of a
// primary-constructor parameter declared `Object` or an interface holds the box
// that it refers to. The disposer of the object releases the slot, so a slot
// that shares its box with another holder needs a reference of its own.

#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"         // runAotChecked
#include "test_harness.hpp"

namespace {

// Runs `body` 100 times against `decls`. The program must print `out`, with
// neither a memory error nor a leak.
void expectClean(const std::string& decls, const std::string& body,
                 const std::string& out) {
    auto r = bezel::test::runAotChecked(
        "module M; import System;"
        "public record Pt(X: int, Y: int);"
        "public interface IShape method Area(): int; end IShape;"
        "public record Sq(S: int): IShape"
        "  public method Area(): int => S * S;"
        "end Sq;" + decls +
        "public class Program"
        "  public static method Main(): int"
        "    var total := 0;"
        "    for var i in 0 ..< 100 do " + body + " end for;"
        "    Console.WriteLine(total);"
        "    return 0;"
        "  end Main;"
        "end Program;");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    for (const auto& d : r.diagnostics.diagnostics()) {
        BEZEL_EXPECT_TRUE(d.message.find("LeakSanitizer") == std::string::npos);
        BEZEL_EXPECT_TRUE(d.message.find("AddressSanitizer") ==
                          std::string::npos);
    }
}

const std::string kK =
    "public class K(v: Object)"
    "  public N: int := 1;"
    "  public method Get(): Object => v;"
    "end K;";
const std::string kBox =
    "public class Box"
    "  private _f: Object := 0;"
    "  public constructor(n: int) _f := n; end constructor;"
    "  public method Get(): Object => _f;"
    "end Box;";

}  // namespace

// The program of the issue: the first holder is disposed before the read.
BEZEL_TEST(primary_ctor_object_param_hold_11491, two_holders_of_one_local) {
    expectClean(kK,
                "var o: Object := i;"
                "using var b := new K(o);"
                "do using var a := new K(o); end do;"
                "total := total + ((b.Get() as int) ?? -1000);",
                "4950\n");
}

// §36.4: the local is a holder like the slot.
BEZEL_TEST(primary_ctor_object_param_hold_11491, local_is_read_after_the_holder_is_gone) {
    expectClean(kK,
                "var o: Object := i;"
                "do using var a := new K(o); end do;"
                "total := total + ((o as int) ?? -1000);",
                "4950\n");
}

// The field of the first object releases its box as well.
BEZEL_TEST(primary_ctor_object_param_hold_11491, field_and_slot_share_a_box) {
    expectClean(kK + kBox,
                "using var x := new Box(i);"
                "do using var a := new K(x.Get()); end do;"
                "total := total + ((x.Get() as int) ?? -1000);",
                "4950\n");
}

// One store in the source, three holders at run time.
BEZEL_TEST(primary_ctor_object_param_hold_11491, a_holder_in_each_turn_of_a_loop) {
    expectClean(kK,
                "var o: Object := i;"
                "for var j in 0 ..< 3 do"
                "  using var a := new K(o);"
                "  total := total + ((a.Get() as int) ?? -1000);"
                "end for;",
                "14850\n");
}

// §22.10: the slot of a base class is filled through the clause.
BEZEL_TEST(primary_ctor_object_param_hold_11491, inheritance_clause_and_new_share_a_box) {
    expectClean(kK + "public class C(w: Object): K(w) end C;",
                "var o: Object := i;"
                "using var k := new K(o);"
                "do using var c := new C(o); end do;"
                "total := total + ((k.Get() as int) ?? -1000);",
                "4950\n");
}

// Control for the count of references: green without the fix, red when the
// slot takes a reference because ONE arm of `??` lends. The box that the other
// arm makes brings its own.
BEZEL_TEST(primary_ctor_object_param_hold_11491, an_arm_that_makes_the_box_hands_it_over) {
    expectClean(kK +
                    "public class Cfg"
                    "  private _d: Object? := null;"
                    "  public method Get(): Object? => _d;"
                    "end Cfg;"
                    "public class Mint"
                    "  public static method Of(n: int): Object => n;"
                    "end Mint;",
                "using var c := new Cfg();"
                "using var a := new K(c.Get() ?? Mint.Of(i));"
                "total := total + ((a.Get() as int) ?? -1000);",
                "4950\n");
}

// Control: green without the fix, red when a store that may not run counts.
// The virtual call makes the local escape, so its release is gone.
BEZEL_TEST(primary_ctor_object_param_hold_11491, only_one_of_two_stores_runs) {
    expectClean(kK +
                    "public class R"
                    "  public virtual method Len(o: Object): int => 1;"
                    "end R;"
                    "public class Q"
                    "  public static method Pick(n: int, r: R): owned K"
                    "    var o: Object := n;"
                    "    var z := r.Len(o);"
                    "    if n mod 2 = 0 then return new K(o); end if;"
                    "    return new K(o);"
                    "  end Pick;"
                    "end Q;",
                "using var r := new R();"
                "using var a := Q.Pick(i, r);"
                "total := total + ((a.Get() as int) ?? -1000);",
                "4950\n");
}
