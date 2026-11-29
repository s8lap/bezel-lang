// Codegen -- spec section 7.5 (`?.` short-circuits: when the receiver is null
// "no member is read, no call is performed, and the argument and index
// expressions of the skipped suffixes are not evaluated either"), section
// 28.3.11 *Unbound owned temporaries* (a temporary is disposed at the end of its
// full expression, so a temporary that was never produced has nothing to
// dispose) and section 28.2 (disposed exactly once), v0.360; issue 9880.
//
// An owned temporary minted as an argument of a `?.` call (`h?.G(new Item())`)
// registers its disposal against a spill slot. On the receiver-null edge the
// argument was never evaluated, so the slot's store never ran, yet the
// registered disposal ran on an UNINITIALISED slot: the program printed its
// `??` fallback and then crashed. The slot is now null-initialised in the entry
// block, so the skipped edge reads null and the null-guarded disposal is a
// no-op.
//
// `Item` counts its live and made instances, so a row sees both "the skipped
// argument was never made" (made=N, not 2N) and "the evaluated one is disposed
// exactly once" (live=0) directly, as well as through ASan / LSan. Every row goes
// through runAotChecked and loops 200 times.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const std::string text = diagnosticText(r);
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs << " allocation(s) / "
                  << leakedBytes << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("internal:") == std::string::npos);
}

// `body` is the body of `Main`; it may use `h: Holder?` (null), `a: Holder?`
// (non-null), `n: int` and `Stat()`.
std::string program(const std::string& body) {
    return R"BZL(
module Conf;
public class Item
  public static live: int := 0;
  public static made: int := 0;
  public static caught: int := 0;
  public constructor()
    Item.live := Item.live + 1;
    Item.made := Item.made + 1;
  end constructor;
  destructor
    Item.live := Item.live - 1;
  end destructor;
end Item;
public class Holder
  public constructor() end constructor;
  public method G(x: Item): int => 1;
  public method G2(x: Item, y: Item): int => 2;
  public method Own(owned x: Item): int
    return 3;
  end Own;
  public method GN(x: Item?): int => 1;
  public method Mk(x: Item): owned Item => new Item();
  public method Late(x: Item): int
    throw new InvalidOperationException("late");
  end Late;
  public method Next(): Holder? => this;
  public method Sum(xs: Array<int>): int
    return xs[0] + xs[1] + xs[2];
  end Sum;
end Holder;
public class Program
  public static method Note()
    Item.caught := Item.caught + 1;
  end Note;
  public static method Stat()
    Console.WriteLine("live=" + Item.live.ToString() + " made=" + Item.made.ToString() + " caught=" + Item.caught.ToString());
  end Stat;
  public static method Main()
    var n := 0;
    var h: Holder? := null;
    var a: Holder? := new Holder();
)BZL" + body + R"BZL(
  end Main;
end Program;
)BZL";
}

}  // namespace

// The issue's repro (probe n3), looped: a `new` temporary argument of a `?.`
// call on a null receiver. Red on the base: the disposal of the never-made
// temporary ran on an undef slot (SEGV after the fallback printed).
BEZEL_TEST(nullcond_skipped_arg_temp_dispose_9880,
           issue_repro_new_argument_on_null_receiver_7_5) {
    expectClean(runAotChecked(program(
        "    for var i in 0..<200 do\n"
        "      n := n + (h?.G(new Item()) ?? 1000);\n"
        "    end for;\n"
        "    Console.WriteLine(n);\n"
        "    Stat();\n")), "200000\nlive=0 made=0 caught=0\n");
}

// Probe n4: the result is bound first.
BEZEL_TEST(nullcond_skipped_arg_temp_dispose_9880,
           bound_result_on_null_receiver_7_5) {
    expectClean(runAotChecked(program(
        "    for var i in 0..<200 do\n"
        "      var r := h?.G(new Item());\n"
        "      n := n + (r ?? 1000);\n"
        "    end for;\n"
        "    Console.WriteLine(n);\n"
        "    Stat();\n")), "200000\nlive=0 made=0 caught=0\n");
}

// The non-null receiver still makes and disposes the temporary exactly once.
BEZEL_TEST(nullcond_skipped_arg_temp_dispose_9880,
           non_null_receiver_disposes_exactly_once_28_3_11) {
    expectClean(runAotChecked(program(
        "    for var i in 0..<200 do\n"
        "      n := n + (a?.G(new Item()) ?? 1000);\n"
        "    end for;\n"
        "    Console.WriteLine(n);\n"
        "    Stat();\n")), "200\nlive=0 made=200 caught=0\n");
}

// Both edges alternate in one loop: even iterations skip, odd ones evaluate.
BEZEL_TEST(nullcond_skipped_arg_temp_dispose_9880,
           alternating_null_and_non_null_receiver_7_5) {
    expectClean(runAotChecked(program(
        "    var r: Holder? := null;\n"
        "    for var i in 0..<200 do\n"
        "      if i mod 2 = 0 then r := null; else r := a; end if;\n"
        "      n := n + (r?.G(new Item()) ?? 0);\n"
        "    end for;\n"
        "    Console.WriteLine(n);\n"
        "    Stat();\n")), "100\nlive=0 made=100 caught=0\n");
}

// Two temporaries in one skipped call.
BEZEL_TEST(nullcond_skipped_arg_temp_dispose_9880,
           two_temporaries_in_one_skipped_call_7_5) {
    expectClean(runAotChecked(program(
        "    for var i in 0..<200 do\n"
        "      n := n + (h?.G2(new Item(), new Item()) ?? 1000);\n"
        "    end for;\n"
        "    Console.WriteLine(n);\n"
        "    Stat();\n")), "200000\nlive=0 made=0 caught=0\n");
}

// A `?.` call in a `while` condition: every evaluation skips it.
BEZEL_TEST(nullcond_skipped_arg_temp_dispose_9880,
           skipped_call_in_while_condition_7_5) {
    expectClean(runAotChecked(program(
        "    while (h?.G(new Item()) ?? 0) > 0 and n < 200 do\n"
        "      n := n + 1;\n"
        "    end while;\n"
        "    Console.WriteLine(n);\n"
        "    Stat();\n")), "0\nlive=0 made=0 caught=0\n");
}

// A chained `?.`: the middle link is null, so the final call is skipped.
BEZEL_TEST(nullcond_skipped_arg_temp_dispose_9880,
           chained_nullcond_skipped_call_7_5) {
    expectClean(runAotChecked(program(
        "    var m: Holder? := new Holder();\n"
        "    for var i in 0..<200 do\n"
        "      n := n + (h?.Next()?.G(new Item()) ?? 1000);\n"
        "      n := n + (m?.Next()?.G(new Item()) ?? 1000);\n"
        "    end for;\n"
        "    Console.WriteLine(n);\n"
        "    Stat();\n")), "200200\nlive=0 made=200 caught=0\n");
}

// An argument that is itself a `?.` call whose own argument is a temporary: the
// inner call is skipped (null receiver), and so is the outer one on the null
// outer receiver.
BEZEL_TEST(nullcond_skipped_arg_temp_dispose_9880,
           nested_nullcond_call_argument_skipped_7_5) {
    expectClean(runAotChecked(program(
        "    for var i in 0..<200 do\n"
        "      n := n + (a?.GN(h?.Mk(new Item())) ?? 0);\n"
        "      n := n + (h?.GN(a?.Mk(new Item())) ?? 0);\n"
        "    end for;\n"
        "    Console.WriteLine(n);\n"
        "    Stat();\n")), "200\nlive=0 made=0 caught=0\n");
}

// An `owned` formal TRANSFERS the temporary: the callee disposes it, and the
// skipped edge makes none.
BEZEL_TEST(nullcond_skipped_arg_temp_dispose_9880,
           owned_formal_skipped_and_transferred_28_3_11) {
    expectClean(runAotChecked(program(
        "    for var i in 0..<200 do\n"
        "      n := n + (h?.Own(new Item()) ?? 0) + (a?.Own(new Item()) ?? 0);\n"
        "    end for;\n"
        "    Console.WriteLine(n);\n"
        "    Stat();\n")), "600\nlive=0 made=200 caught=0\n");
}

// The callee throws on the non-null edge: the temporary is disposed on the
// unwind edge; the null edge makes none.
BEZEL_TEST(nullcond_skipped_arg_temp_dispose_9880,
           throwing_non_null_edge_28_3_11) {
    expectClean(runAotChecked(program(
        "    for var i in 0..<200 do\n"
        "      try\n"
        "        n := n + (h?.Late(new Item()) ?? 0);\n"
        "        n := n + (a?.Late(new Item()) ?? 0);\n"
        "      catch\n"
        "        InvalidOperationException => Note(),\n"
        "      end try;\n"
        "    end for;\n"
        "    Console.WriteLine(n);\n"
        "    Stat();\n")), "0\nlive=0 made=200 caught=200\n");
}

// A collection literal at a borrowed collection formal is an unbound owned
// temporary too (its disposal slot has the same shape).
BEZEL_TEST(nullcond_skipped_arg_temp_dispose_9880,
           skipped_collection_literal_argument_7_5) {
    expectClean(runAotChecked(program(
        "    for var i in 0..<200 do\n"
        "      n := n + (h?.Sum([1, 2, 3]) ?? 1000);\n"
        "      n := n + (a?.Sum([1, 2, 3]) ?? 1000);\n"
        "    end for;\n"
        "    Console.WriteLine(n);\n"
        "    Stat();\n")), "201200\nlive=0 made=0 caught=0\n");
}
