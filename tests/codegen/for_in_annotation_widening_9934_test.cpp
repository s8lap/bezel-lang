// fix #9934 — a `for` loop variable whose annotation is IMPLICITLY CONVERTIBLE
// from the source's element type (widening, or the nullable of it) was typed
// by sema as the annotation but still held the SOURCE element's LLVM value, so
// a use that is not arithmetic (`Console.WriteLine(x)`, `x ?? 0`) emitted
// malformed IR (`bz_double_to_string_r(i64)`) or crashed the compiler.
//
// spec §21.4 (v0.361): "An optional type annotation must match or be
// implicitly convertible from the source's element type." The variable then
// has the annotated type; §5.1 gives the conversions (int/long/uint -> long /
// float / double; `S -> T?`).
//
// The ORACLE is the RUN with exact stdout (AOT harness, LeakSanitizer).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

void expectRuns(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

JitResult run(const std::string& body) {
    return runAotChecked(std::string("module P9934;\nimport System;\n"
        "import System.Collections;\npublic class Program\n"
        "  public static method Main(): int\n") + body +
        "    return 0;\n  end Main;\nend Program;\n");
}

}  // namespace

BEZEL_TEST(for_in_annotation_widening_9934, long_to_double_printed_directly) {
    expectRuns(run(R"BZL(
    var a := new Array<long>();
    a.Add(4L); a.Add(5000000000L);
    for var x: double in a do Console.WriteLine(x); end for;
)BZL"), "4\n5e+09\n");
}

BEZEL_TEST(for_in_annotation_widening_9934, int_to_float_printed_directly) {
    expectRuns(run(R"BZL(
    var a := new Array<int>();
    a.Add(4); a.Add(-7);
    for var x: float in a do Console.WriteLine(x); end for;
)BZL"), "4\n-7\n");
}

BEZEL_TEST(for_in_annotation_widening_9934, nullable_target_is_a_real_nullable) {
    expectRuns(run(R"BZL(
    var a := new Array<int>();
    a.Add(7); a.Add(0);
    for var x: int? in a do
      Console.WriteLine(x ?? 99);
      Console.WriteLine(x <> null);
    end for;
    var b := new Array<int>();
    b.Add(3);
    for var y: long? in b do Console.WriteLine(y ?? 99L); end for;
)BZL"), "7\nTrue\n0\nTrue\n3\n");
}

BEZEL_TEST(for_in_annotation_widening_9934, unsigned_source_zero_extends) {
    expectRuns(run(R"BZL(
    var a := new Array<uint>();
    a.Add(4000000000u);
    for var x: long in a do Console.WriteLine(x); end for;
    for var x: double in a do Console.WriteLine(x); end for;
)BZL"), "4000000000\n4e+09\n");
}

BEZEL_TEST(for_in_annotation_widening_9934, range_with_widened_annotation) {
    expectRuns(run(R"BZL(
    for var i: double in 1..2 do Console.WriteLine(i); end for;
    for var j: long? in 1..2 do Console.WriteLine(j ?? 0L); end for;
)BZL"), "1\n2\n1\n2\n");
}
