// fix #9933 — a `for` over a `Dictionary` / `SortedDictionary` with a PRIMITIVE
// loop-variable annotation was accepted (then died in codegen with malformed
// IR, or compiled and ran on the record's address).
//
// spec §21.4 (v0.361): "An optional type annotation must match or be
// implicitly convertible from the source's element type." The element type of
// a dictionary is `DictionaryEntry<K, V>` (stdlib §4.8 / §4.12), a record, and
// §5.1's closed table has no conversion from a record to a primitive.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

JitResult rejectProgram(const std::string& body) {
    return runAot(std::string("module P9933;\nimport System;\n"
        "import System.Collections;\npublic class Program\n"
        "  public static method Main(): int\n") + body +
        "    return 0;\n  end Main;\nend Program;\n");
}

void expectRejected(const JitResult& r) {
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "21.4"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "record `DictionaryEntry`"));
    BEZEL_EXPECT_FALSE(bezel::test::diagnosticMessageContains(r, "the the"));
    BEZEL_EXPECT_FALSE(bezel::test::diagnosticMessageContains(r, "internal:"));
}

}  // namespace

BEZEL_TEST(for_in_dictionary_entry_annotation_9933, dictionary_string_annotation_rejected) {
    expectRejected(rejectProgram(R"BZL(
    var d := new Dictionary<string, int>();
    d["a"] := 1;
    for var e: string in d do Console.WriteLine(1); end for;
)BZL"));
}

BEZEL_TEST(for_in_dictionary_entry_annotation_9933, dictionary_int_annotation_rejected) {
    expectRejected(rejectProgram(R"BZL(
    var d := new Dictionary<string, int>();
    d["a"] := 1;
    for var e: int in d do Console.WriteLine(1); end for;
)BZL"));
}

BEZEL_TEST(for_in_dictionary_entry_annotation_9933, sorted_dictionary_bool_annotation_rejected) {
    expectRejected(rejectProgram(R"BZL(
    var d := new SortedDictionary<int, int>();
    d[1] := 1;
    for var e: bool in d do Console.WriteLine(1); end for;
)BZL"));
}
