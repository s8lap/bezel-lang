// #2740: reading a node of a dictionary literal tree through an entry of its loop.
//
// Language spec v0.387. §15.4: the nested literals of `["a": [1, 2]]` belong to the
// tree, which frees them with its root. `kv.Value` in `for var kv in groups` is a
// borrow of such a node (§29.1), and a read through it keeps nothing.
//
// Every row runs with AddressSanitizer and LeakSanitizer (runAotChecked) and loops.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

BEZEL_TEST(literal_tree_entry_value, spec_15_4_nodes_read_through_the_entry_are_freed) {
    JitResult r = runAotChecked(
        "module M;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "public class Program\n"
        "  static method Flat(i: int): int\n"
        "    var g: Dictionary<string, Array<int>> := [\"a\": [1, i], \"b\": [3]]; var n := 0;\n"
        "    for var kv in g do\n"
        "      n := n + kv.Key.Length + kv.Value.Count + kv.Value[0];\n"
        "      for var x in kv.Value do n := n + x; end;\n"
        "    end;\n"
        "    return n;\n"
        "  end Flat;\n"
        "  static method Deep(i: int): int\n"
        "    var g: Dictionary<string, Array<Array<string>>> := [\"a\": [[$\"p{i}\"], [\"q\"]]];\n"
        "    var last := \"\";\n"
        "    for var kv in g do\n"
        "      for var row in kv.Value do last := row[0]; end;\n"
        "      last := last + kv.Value[0][0];\n"
        "    end;\n"
        "    return last.Length;\n"
        "  end Deep;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<50 do t := t + Flat(2) + Deep(i mod 10); end;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "900\n");
}

BEZEL_TEST(literal_tree_entry_value, spec_15_4_node_reached_by_index_is_iterated) {
    JitResult r = runAotChecked(
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  static method Go(i: int): int\n"
        "    var r: Array<Array<Array<int>>> := [[[i], [2]], [[3]]]; var n := 0;\n"
        "    for var x in r[0] do n := n + x.Count + x[0]; end;\n"
        "    return n;\n"
        "  end Go;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<50 do t := t + Go(1); end;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "250\n");
}
