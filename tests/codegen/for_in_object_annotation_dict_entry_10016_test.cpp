// fix #10016 (completes #9987) — the `Object`-annotated `for` boxing arm took
// the element type as the receiver's FIRST generic argument, which for
// `Dictionary<K,V>` / `SortedDictionary<K,V>` is the KEY, not the iterated
// `DictionaryEntry<K,V>` (stdlib §4.8): `kv is int` was true and the body
// read the KEY. The element of such a loop is an ENTRY (§21.4), never a key,
// so a test of the loop variable against the key type must be false.
//
// spec §21.4 (v0.361): "An optional type annotation must match or be
// implicitly convertible from the source's element type", and the loop
// variable then HAS the annotated type. spec §5.1 *Reference conversions*
// (v0.361): "any type to `Object`: reference types (classes including the
// heap arrays, interfaces, `string`, function types) directly; value types
// (primitives, records, enums, choices, non-owning inline arrays, the unit
// type) by boxing (§8.6)". spec §8.6 (v0.361): "When a value type is used
// where `Object` (or an interface implemented by the value type) is expected,
// the value is boxed: a heap-allocated wrapper holds the value."
//
// The ORACLE is the RUN with exact stdout (AOT harness, LeakSanitizer).

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

JitResult run(const std::string& body) {
    return runAotChecked(std::string("module P10016;\nimport System;\n"
        "import System.Collections;\npublic class Program\n"
        "  public static method Main(): int\n") + body +
        "    return 0;\n  end Main;\nend Program;\n");
}

}  // namespace


// `kv` iterates ENTRIES (§21.4, stdlib §4.8), never keys: `kv is <key type>`
// is false. 200 iterations so a box minted per iteration would show as a leak.
BEZEL_TEST(for_in_object_annotation_dict_entry_10016, dictionary_int_int_is_not_the_key) {
    expectClean(run(R"BZL(
    var d := new Dictionary<int, int>(); d.Add(7, 9);
    var keyHits := 0;
    for var k in 0..<200 do
      for var kv: Object in d do
        if kv is int then keyHits := keyHits + 1; end if;
      end for;
    end for;
    Console.WriteLine(keyHits);
)BZL"), 0, "0\n");
}

BEZEL_TEST(for_in_object_annotation_dict_entry_10016, sorted_dictionary_int_int_is_not_the_key) {
    expectClean(run(R"BZL(
    var d := new SortedDictionary<int, int>(); d.Add(7, 9);
    var keyHits := 0;
    for var k in 0..<200 do
      for var kv: Object in d do
        if kv is int then keyHits := keyHits + 1; end if;
      end for;
    end for;
    Console.WriteLine(keyHits);
)BZL"), 0, "0\n");
}

BEZEL_TEST(for_in_object_annotation_dict_entry_10016, dictionary_long_string_is_not_the_key) {
    expectClean(run(R"BZL(
    var d := new Dictionary<long, string>(); d.Add(3, "x");
    var keyHits := 0;
    for var k in 0..<200 do
      for var kv: Object in d do
        if kv is long then keyHits := keyHits + 1; end if;
      end for;
    end for;
    Console.WriteLine(keyHits);
)BZL"), 0, "0\n");
}
