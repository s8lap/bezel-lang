// Two local types of one name are two types.
//
// spec §21.10 *Semantics* (v0.370): "Identity is per-declaration: two
// same-shaped local records in different methods are distinct types". Each
// `record Lr` below brings its own `CompareTo`, and a sort of its values must
// call that one (§9.6, stdlib §4.4).
//
// The helper functions of a type are found again by the type's name, and a
// local type's name was `<module>.<name>`: the second `Lr` got the comparator
// of the first, and both sorts printed 123.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// A `record Lr` that orders by `order`, and a sort of three of them.
std::string sortedLocal(const std::string& order) {
    return "    record Lr(n: int, m: int): IComparable<Lr>\n"
           "      public method CompareTo(other: Lr): int => " + order + ";\n"
           "    end Lr;\n"
           "    using var xs := new Array<Lr>();\n"
           "    xs.Add(new Lr(3, 0)); xs.Add(new Lr(1, 0)); xs.Add(new Lr(2, 0));\n"
           "    xs.Sort();\n"
           "    Console.WriteLine($\"{xs[0].n}{xs[1].n}{xs[2].n}\");\n";
}

const std::string kUp = "this.n - other.n";
const std::string kDown = "other.n - this.n";

JitResult run(const std::string& members, const std::string& main) {
    return runAotChecked("module P2110;\nimport System;\n"
                         "import System.Collections;\n"
                         "public class Program\n" + members +
                         "  public static method Main(): int\n" + main +
                         "    return 0;\n  end Main;\nend Program;\n");
}

void expectPrints(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

BEZEL_TEST(local_type_identity_21_10, records_of_two_methods_spec_21_10) {
    expectPrints(run("  static method Up()\n" + sortedLocal(kUp) + "  end Up;\n" +
                         "  static method Down()\n" + sortedLocal(kDown) +
                         "  end Down;\n",
                     "    Up(); Down();\n"),
                 "123\n321\n");
}

// Two overloads: the member's name alone does not tell the two apart.
BEZEL_TEST(local_type_identity_21_10, records_of_two_overloads_spec_21_10) {
    expectPrints(run("  static method Go(x: int)\n" + sortedLocal(kUp) +
                         "  end Go;\n  static method Go(x: string)\n" +
                         sortedLocal(kDown) + "  end Go;\n",
                     "    Go(1); Go(\"a\");\n"),
                 "123\n321\n");
}

// Two blocks of one method, whose scopes do not meet.
BEZEL_TEST(local_type_identity_21_10, records_of_two_blocks_spec_21_10) {
    expectPrints(run("", "    do\n" + sortedLocal(kUp) + "    end;\n    do\n" +
                             sortedLocal(kDown) + "    end;\n"),
                 "123\n321\n");
}
