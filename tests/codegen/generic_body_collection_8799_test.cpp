// #8799: a borrowing collection that a generic method body creates.
//
// Language spec v0.387. §15.4: a collection literal is "a fresh owned production".
// §37.5: a plain `var` that holds one releases it on every edge that leaves its
// scope, in a generic body as in any other.
//
// Every row runs with AddressSanitizer and LeakSanitizer (runAotChecked) and loops.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

JitResult generic(const std::string& members, const std::string& call) {
    return runAotChecked(
        "module M;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "import System.Linq;\n"
        "public class Program\n" +
        members +
        "  public static method Main(): int\n"
        "    var t := 0; using var src: Array<int> := [4, 5, 6];\n"
        "    using var ss: Array<string> := [\"ab\", \"c\"];\n"
        "    for var i in 0..<50 do t := t + " + call + "; end;\n"
        "    Console.WriteLine($\"{t} {src.Count} {ss[0]}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
}

void expectClean(const JitResult& r, const char* out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

BEZEL_TEST(generic_body_collection, spec_37_5_literal_and_snapshot_locals) {
    expectClean(generic("  static method G<T>(p: T, src: Array<T>): int\n"
                        "    var a: Array<int> := [1, 2, 3]; var b: Array<T> := [p, p];\n"
                        "    var c := src.ToArray(); var d := src.Reversed();\n"
                        "    return a.Count + b.Count + c.Count + d.Count;\n"
                        "  end G;\n",
                        "G<int>(i, src) + G<string>($\"s{i}\", ss)"),
                "1000 3 ab\n");
}

BEZEL_TEST(generic_body_collection, spec_37_5_dictionary_set_and_early_exits) {
    expectClean(generic("  static method G<T>(p: T, i: int): int\n"
                        "    var d: Dictionary<string, int> := [$\"k{i}\": 1];\n"
                        "    var s: Set<int> := [1, 2];\n"
                        "    if i mod 3 = 0 then throw new ArgumentException(\"k\"); end;\n"
                        "    if i mod 3 = 1 then return d.Count; end;\n"
                        "    return s.Count;\n"
                        "  end G;\n"
                        "  static method Try(i: int): int\n"
                        "    try return G<bool>(true, i);\n"
                        "    catch e: ArgumentException => return 0; end try;\n"
                        "  end Try;\n",
                        "Try(i)"),
                "49 3 ab\n");
}
