// fix #10017 (completes #9987 / #10016) — the remaining shapes of an
// `Object`-annotated `for` variable that was not a §8.6 box:
//
//   1. a `string` source (element `char`): the lowering's source-element
//      heuristic read the iterable's first generic argument, which a `string`
//      has none of, so no box was minted and every char printed
//      "System.Object";
//   2. `Array<T>` read inside a specialised generic body: the element was the
//      TYPE PARAMETER `T`, unresolved, so the same;
//   3. the per-iteration box leaked when the body REBOUND the variable and
//      when the body was an iterator or an async method;
//   4. a `Dictionary` / `SortedDictionary` ENTRY source: the element is a
//      `DictionaryEntry<K, V>` record (stdlib §4.8), a value type, so the
//      variable holds a §8.6 box of it.
//
// spec §21.4 (v0.361): "An optional type annotation must match or be
// implicitly convertible from the source's element type", and the loop
// variable then HAS the annotated type. spec §5.1 *Reference conversions*
// (v0.361): "any type to `Object`: reference types (classes including the
// heap arrays, interfaces, `string`, function types) directly; value types
// (primitives, records, enums, choices, non-owning inline arrays, the unit
// type) by boxing (§8.6)". spec §8.6 (v0.361): "When a value type is used
// where `Object` (or an interface implemented by the value type) is expected,
// the value is boxed: a heap-allocated wrapper holding the value."
//
// Item 4 needed the entry's box itself (#10030, pinned by
// dict_entry_box_object_10030_test.cpp); its row here is the loop shape.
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

JitResult run(const std::string& members, const std::string& body) {
    return runAotChecked(std::string("module P10017;\nimport System;\n"
        "import System.Collections;\nimport System.Threading.Tasks;\n"
        "public class Program\n") + members +
        "  public static method Main(): int\n" + body +
        "    return 0;\n  end Main;\nend Program;\n");
}

JitResult runAsync(const std::string& members, const std::string& body) {
    return runAotChecked(std::string("module P10017;\nimport System;\n"
        "import System.Collections;\nimport System.Threading.Tasks;\n"
        "public class Program\n") + members +
        "  public static async method Main(): Task<int>\n" + body +
        "    return 0;\n  end Main;\nend Program;\n");
}

}  // namespace

// 1. A `string` source iterates `char`s (§4.6, §21.4), each a §8.6 box. The
// first loop prints them; the 200x loop would leak a box per iteration.
BEZEL_TEST(for_in_object_annotation_remaining_10017, string_source_boxes_each_char) {
    expectClean(run("", R"BZL(
    for var c: Object in "hi" do Console.WriteLine(c); end for;
    var n := 0;
    for var k in 0..<200 do
      for var c: Object in "hi" do
        if c is char then n := n + 1; end if;
      end for;
    end for;
    Console.WriteLine(n);
)BZL"), 0, "h\ni\n400\n");
}

// 2. `Array<T>` read at T := int in the specialised body: the element is the
// type parameter's INSTANTIATION, a value type, so the variable holds a box.
BEZEL_TEST(for_in_object_annotation_remaining_10017, generic_array_element_boxes_at_value_instantiation) {
    expectClean(run(R"BZL(
  public static method Show<T>(a: Array<T>)
    for var x: Object in a do Console.WriteLine(x); end for;
  end Show;
  public static method CountInts<T>(a: Array<T>): int
    var n := 0;
    for var x: Object in a do
      if x is int then n := n + 1; end if;
    end for;
    return n;
  end CountInts;
)BZL", R"BZL(
    var a := new Array<int>(); a.Add(3); a.Add(4);
    Show<int>(a);
    var n := 0;
    for var k in 0..<200 do n := n + CountInts<int>(a); end for;
    Console.WriteLine(n);
)BZL"), 0, "3\n4\n400\n");
}

// 3a. A REBIND of the loop variable (`x := "str"`) displaces the box this
// iteration minted: that box is released at the rebind, not leaked.
BEZEL_TEST(for_in_object_annotation_remaining_10017, rebind_of_the_loop_variable_releases_the_displaced_box) {
    expectClean(run("", R"BZL(
    var ints := new Array<int>(); ints.Add(1); ints.Add(2);
    var n := 0;
    for var k in 0..<400 do
      for var x: Object in ints do
        x := "str";
        if x is string then n := n + 1; end if;
      end for;
    end for;
    Console.WriteLine(n);
)BZL"), 0, "800\n");
}

// 3b. An iterator body: the per-iteration box is released at the end of its
// iteration, after the resume that follows the `yield`.
BEZEL_TEST(for_in_object_annotation_remaining_10017, iterator_body_releases_the_per_iteration_box) {
    expectClean(run(R"BZL(
  public static method Gen(a: Array<int>): IEnumerable<string>
    for var x: Object in a do yield return x.ToString(); end for;
  end Gen;
)BZL", R"BZL(
    var a := new Array<int>(); a.Add(1); a.Add(2);
    var total := 0;
    for var k in 0..<200 do
      for var s in Gen(a) do total := total + s.Length; end for;
    end for;
    Console.WriteLine(total);
    for var s in Gen(a) do Console.WriteLine(s); end for;
)BZL"), 0, "400\n1\n2\n");
}

// 3c. An async body whose iteration SUSPENDS (`await`): the box survives the
// suspension and is released at the end of its iteration.
BEZEL_TEST(for_in_object_annotation_remaining_10017, async_body_releases_the_per_iteration_box) {
    expectClean(runAsync(R"BZL(
  public static async method Sum(a: Array<int>): Task<int>
    var n := 0;
    for var x: Object in a do
      await Task.Delay(1);
      if x is int then n := n + 1; end if;
    end for;
    return n;
  end Sum;
)BZL", R"BZL(
    var a := new Array<int>(); a.Add(1); a.Add(2);
    var total := 0;
    for var k in 0..<50 do total := total + await Sum(a); end for;
    Console.WriteLine(total);
)BZL"), 0, "100\n");
}

// 4. A `Dictionary<K, V>` source (§21.4, v0.368): the variable holds a box of
// the ENTRY, which answers the entry's type tests and no component's, renders
// as §9.1's positional records do, and is released at the end of its iteration
// (§28.9).
BEZEL_TEST(for_in_object_annotation_remaining_10017, dictionary_entry_source_boxes_the_entry) {
    expectClean(run("", R"BZL(
    var d := new Dictionary<string, int>();
    d.Add("a", 1);
    d.Add("b", 2);
    var entryHits := 0;
    var otherHits := 0;
    var text := "";
    for var kv: Object in d do
      if kv is DictionaryEntry<string, int> then entryHits := entryHits + 1; end if;
      if kv is int then otherHits := otherHits + 1; end if;
      if kv is string then otherHits := otherHits + 1; end if;
      text := kv.ToString();
    end for;
    Console.WriteLine(entryHits);
    Console.WriteLine(otherHits);
    Console.WriteLine(text);
    for var k in 0..<200 do
      for var kv: Object in d do
        if kv is DictionaryEntry<string, int> then entryHits := entryHits + 1; end if;
      end for;
    end for;
    Console.WriteLine(entryHits);
)BZL"), 0, "2\n0\nDictionaryEntry(Key: b, Value: 2)\n402\n");
}
