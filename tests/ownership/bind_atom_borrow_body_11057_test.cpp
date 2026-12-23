// Issue #11057 — `Take((var z := 1; k.G))` was accepted at an `owned`
// parameter, so the callee freed a value its holder frees again.
//
// §17.15: "the atom's value, type, and ownership classification are the
// body's". The borrow classifier (`MethodOwnership::ownedArgSourceIsBorrow`)
// did not look into the atom. It now classifies the atom by its body, for every
// sink that asks.
//
// On the base every program below is accepted.

#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& body, const std::string& members = "") {
    return R"(module M;
public class I
  public N: int := 7;
  destructor
    Console.WriteLine("dtor I");
  end destructor;
end I;
public class K
  public owned F: I := new I();
  public property G: I => this.F;
  public method Get(): I => this.F;
end K;
public class H
  public owned F: I := new I();
end H;
public class Program
  static method Take(owned i: I)
    i.Dispose();
  end Take;
)" + members +
           R"(  public static method Main(): int
    using var k := new K();
)" + body +
           R"(
    return 0;
  end Main;
end Program;
)";
}

constexpr char kBorrowPassed[] =
    "a borrow cannot be passed where an `owned` value is required";

}  // namespace

// The issue's repro, and the other bodies that are a borrow.
BEZEL_TEST(bind_atom_borrow_body_11057,
           borrowed_body_is_refused_at_an_owned_argument_spec_17_15) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"property", program("Take((var z := 1; k.G));")},
             {"field", program("Take((var z := 1; k.F));")},
             {"call", program("Take((var z := 1; k.Get()));")},
             {"standard-library property",
              program("using var l := new LinkedList<I>(); "
                      "using var i := new I(); l.AddLast(i); "
                      "Take((var z := 1; l.First!));")},
             {"element", program("using var a := new Array<I>(); "
                                 "using var i := new I(); a.Add(i); "
                                 "Take((var z := 0; a[z]));")},
             {"nested atom",
              program("Take((var z := 1; (var y := 2; k.G)));")},
             {"`!` over the atom", program("Take((var z := 1; k.G)!);")},
             {"conditional body",
              program("Take((var z := 1; (if z = 1 then k.G else k.F)));")},
             {"atom as a conditional arm",
              program("Take((if k.F.N = 7 then (var z := 1; k.G) "
                      "else k.F));")}},
            kBorrowPassed),
        "");
}

// §17.15: "An atom cannot transfer its own binding out as its result". §28.8
// (K3.3): the transfer of a named owned binding is spelled `move x`.
BEZEL_TEST(bind_atom_borrow_body_11057,
           body_naming_a_binding_does_not_transfer_it_spec_17_15) {
    BEZEL_EXPECT_EQ(
        notRefused({{"clause binding", program("Take((var y := k.G; y));")},
                    {"clause binding read through another",
                     program("Take((var y := k; var w := y.G; w));")},
                    {"owned local", program("var o := new I(); "
                                            "Take((var z := 1; o));")},
                    {"`using var` local",
                     program("using var o := new I(); "
                             "Take((var z := 1; o));")}},
                   kBorrowPassed),
        "");
}

// The other sinks that ask the same classifier.
BEZEL_TEST(bind_atom_borrow_body_11057,
           borrowed_body_is_refused_at_every_other_owned_sink_spec_28_3_4) {
    BEZEL_EXPECT_EQ(
        notRefused({{"owned field store", program("using var h := new H(); "
                                                  "h.F := (var z := 1; k.G);")}},
                   "a borrow cannot be stored into an `owned` field"),
        "");
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"OwningArray.Add",
              program("using var a := new OwningArray<I>(); "
                      "a.Add((var z := 1; k.G));")}},
            kBorrowPassed),
        "");
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"`return`",
              program("using var x := Program.Get(k);",
                      "  static method Get(k: K): owned I "
                      "    return (var z := 1; k.G); "
                      "  end Get;\n")},
             {"expression body",
              program("using var x := Program.Get(k);",
                      "  static method Get(k: K): owned I => "
                      "(var z := 1; k.G);\n")},
             {"lambda body",
              program("var f: () -> owned I := lambda() => (var z := 1; k.G); "
                      "using var x := f();")}},
            "a borrow cannot be returned as an `owned` value"),
        "");
}
