// Spec-derived tests for ergonomics feature F4 (#8472, tracker #3848),
// MILESTONE STEP 1: `Counter<K>` (stdlib §4.20).
//
// THESE ROWS ARE EXPECTED RED until the implementation lands (milestone step
// 3).  Every row's expected value comes from a spec sentence cited at the row,
// never from what the compiler does.  Implementation lanes must leave this
// file unmodified except to fix a demonstrated test bug.
//
// DOCUMENTS (the revision of each is in its header):
//   stdlib = docs/Bezel_Standard_Library.md, v0.360
//            §4.20 `Counter<K>` (the whole section), §4.8 `Dictionary<K, V>`
//            (insertion order, "Removing a key and re-adding it places it at
//            the end"), §1 (key membership is `Contains`; `Remove`'s result;
//            value-copy members), §5 (the `IEnumerable<T>` operators), §6.8
//            `Domain`, §6.9 `Channel<T>`
//   spec   = docs/Bezel_Language_Spec.md, v0.360
//            §17.5 the `in` operator, §3.6 derived type properties (hashable),
//            §14.2 constraints, §8.3 equality, §15.4 / §28.11 the store rule,
//            §22.15 pure members, §30.14 sendable types, §26.4 generic
//            extensions, §2.2 / §2.3 imports and always-available names,
//            §28.9 trivial-dispose
//
// THE ORACLE.  Every row runs a real program through the AOT path (`runAot`,
// or `runAotChecked` for the two leak rows) and asserts the program's STDOUT
// and EXIT STATUS; a reject row asserts the diagnostic's LOCATION (the line of
// the offending construct), that the failure is not the pre-feature
// "unresolved type name", and (where the spec says what a diagnostic names)
// the substrings the spec requires.  The spec states no diagnostic wording, so
// no reject row pins wording beyond the property/member NAME.
//
// NOT ROWS (see the commit body / handback for the reasons):
//   * `Counter<K>` has NO indexer and NO ranking member (`MostCommon` and the
//     like): §4.20 declares neither, so there is no documented "value for an
//     absent key" except `CountOf` returning 0.  The absence of an indexer is
//     not stated as a rejection (spec question Q1 in the handback).
//   * `Counter<V>` at an unconstrained type parameter `V` (the §4.20
//     parenthetical): blocked on #5521 (§14.2 type-parameter arguments are not
//     decided at the naming), independent of F4; see the handback.
//   * `Counter<Type>` sendability: `typeof` is "not yet implemented"
//     (reflection), so no `Type` value can be written yet.
//   * `Counter<K>` instantiated by a non-hashable generic argument through an
//     IMPORTED module: needs a second module; module-area work.

#include <string>
#include <vector>

#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// A program that must RUN and print exactly `want`, exiting 0.
void expectOut(const std::string& src, const std::string& want) {
    JitResult r = runAot(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, want);
}

// The same, under the generated-code ASan/LSan oracle (leak / double free).
void expectOutChecked(const std::string& src, const std::string& want) {
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, want);
}

// 1-based line of the first occurrence of `needle` in `src`, or -1.
int lineOf(const std::string& src, const std::string& needle) {
    auto pos = src.find(needle);
    if (pos == std::string::npos) return -1;
    int line = 1;
    for (std::size_t i = 0; i < pos; ++i)
        if (src[i] == '\n') ++line;
    return line;
}

std::string diagText(const JitResult& r) {
    std::string all;
    for (const auto& d : r.diagnostics.diagnostics()) all += d.message + "\n";
    return all;
}

// A program the spec says is a compile error AT the line holding `needle`.
// `contains` are substrings the diagnostic must carry (the spec says what it
// names); `absent` are substrings it must NOT carry, chiefly the pre-feature
// "unresolved type name" (a compiler that does not know `Counter` rejects
// EVERY use of it, which is not the rule under test).
void expectRejectedAt(const std::string& src, const std::string& needle,
                      const std::vector<std::string>& contains,
                      const std::vector<std::string>& absent) {
    JitResult r = runAot(src);
    BEZEL_EXPECT_FALSE(r.ran);
    const std::string text = diagText(r);
    const int line = lineOf(src, needle);
    BEZEL_EXPECT_TRUE(line > 0);
    BEZEL_EXPECT_TRUE(text.find("prog.bzl:" + std::to_string(line) + ":") !=
                      std::string::npos);
    for (const auto& c : contains) BEZEL_EXPECT_TRUE(text.find(c) != std::string::npos);
    for (const auto& a : absent) BEZEL_EXPECT_TRUE(text.find(a) == std::string::npos);
}

}  // namespace


// stdlib §4.20 (v0.360), the closing example "The counting idiom": `using var
// tally := new Counter<string>(); for var word in words do
// tally.Increment(word); end;`.
// Absent keys are created at the delta (default 1), present keys update in
// place, iteration is insertion-ordered (§4.20).
// Words the, cat, the, dog, the, cat give the:3, cat:2, dog:1 in first-seen
// order.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_example_counting_idiom) {
    const std::string src = R"BZL(module A1;

public class Program
  public static method Main()
    var words: Array<string> := ["the", "cat", "the", "dog", "the", "cat"];
    using var tally := new Counter<string>();
    for var word in words do
      tally.Increment(word);
    end;
    for var e in tally do
      Console.WriteLine($"{e.Key} {e.Value}");
    end;
  end Main;
end Program;
)BZL";
    expectOut(src, "the 3\ncat 2\ndog 1\n");
}

// stdlib §4.20 member comment: `Increment(key: K, delta: int := 1); // absent
// key is created at `delta``. Corpus twin: l4_20_0001.
// Default delta is 1 (`delta: int := 1`); an explicit delta of 5 creates the
// key at 5.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_increment_absent_key_is_created_at_delta) {
    const std::string src = R"BZL(module A2;

public class Program
  public static method Main()
    using var tally := new Counter<string>();
    tally.Increment("a");
    tally.Increment("b", 5);
    Console.WriteLine(tally.CountOf("a"));
    Console.WriteLine(tally.CountOf("b"));
    Console.WriteLine(tally.Count);
  end Main;
end Program;
)BZL";
    expectOut(src, "1\n5\n2\n");
}

// stdlib §4.20: `Increment` on an existing key updates in place; `Count` is
// "distinct keys currently stored", so it stays 1.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_increment_on_present_key_accumulates) {
    const std::string src = R"BZL(module A3;

public class Program
  public static method Main()
    using var tally := new Counter<string>();
    tally.Increment("a");
    tally.Increment("a", 2);
    tally.Increment("a", 3);
    Console.WriteLine(tally.CountOf("a"));
    Console.WriteLine(tally.Count);
  end Main;
end Program;
)BZL";
    expectOut(src, "6\n1\n");
}

// stdlib §4.20: `CountOf(key: K): int; // 0 when absent`. Corpus twin:
// l4_20_0002.
// A lookup that returned 0 for an absent key and inserted it would make
// `Contains` and `Count` lie about "present" (§4.20: `Contains` "distinguishes
// present-at-zero from absent"; `Count`: "distinct keys currently stored"), so
// after CountOf the key is still absent.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_countof_absent_key_is_zero_and_does_not_insert) {
    const std::string src = R"BZL(module A4;

public class Program
  public static method Main()
    using var tally := new Counter<string>();
    Console.WriteLine(tally.CountOf("missing"));
    tally.Increment("a");
    Console.WriteLine(tally.CountOf("missing"));
    var present := tally.Contains("missing");
    Console.WriteLine($"{present}");
    Console.WriteLine(tally.Count);
  end Main;
end Program;
)BZL";
    expectOut(src, "0\n0\nFalse\n1\n");
}

// stdlib §4.20: `Contains(key: K): bool; // distinguishes present-at-zero from
// absent`; `CountOf` "returns `0` for both an absent key and a present-at-zero
// key". Corpus twin: l4_20_0003.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_contains_distinguishes_present_at_zero_from_absent) {
    const std::string src = R"BZL(module A5;

public class Program
  public static method Main()
    using var tally := new Counter<string>();
    tally.Increment("a", 0);
    var presentAtZero := tally.Contains("a");
    var absent := tally.Contains("zz");
    Console.WriteLine($"{presentAtZero}");
    Console.WriteLine($"{absent}");
    Console.WriteLine(tally.CountOf("a"));
    Console.WriteLine(tally.CountOf("zz"));
    Console.WriteLine(tally.Count);
  end Main;
end Program;
)BZL";
    expectOut(src, "True\nFalse\n0\n0\n1\n");
}

// stdlib §4.20 `Contains` comment: "enables `key in tally` (spec §17.5)"; spec
// §17.5 (v0.360): `x in collection` is `collection.Contains(x)` and negation
// is `not (x in c)`.
// A present-at-zero key is `in` the tally; an absent key is not.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_key_in_tally_resolves_through_contains) {
    const std::string src = R"BZL(module A6;

public class Program
  public static method Main()
    using var tally := new Counter<string>();
    tally.Increment("a");
    tally.Increment("z", 0);
    var hasA := "a" in tally;
    var hasZ := "z" in tally;
    var hasQ := "q" in tally;
    var lacksQ := not ("q" in tally);
    Console.WriteLine($"{hasA}");
    Console.WriteLine($"{hasZ}");
    Console.WriteLine($"{hasQ}");
    Console.WriteLine($"{lacksQ}");
  end Main;
end Program;
)BZL";
    expectOut(src, "True\nTrue\nFalse\nTrue\n");
}

// stdlib §4.20: "Negative `delta` is admitted; a key decremented to zero or
// below is **not** removed — it keeps its position, counts toward `Count`, and
// `CountOf` returns its (possibly zero or negative) value"; `Total` is "sum of
// all counts (may be negative)".
// a: 1 -> 0 -> -2; b created at -3 (an absent key created at a negative
// delta). Corpus twin: l4_20_0004.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_negative_delta_admitted_key_kept_total_may_be_negative) {
    const std::string src = R"BZL(module A7;

public class Program
  public static method Main()
    using var tally := new Counter<string>();
    tally.Increment("a");
    tally.Increment("a", -1);
    Console.WriteLine(tally.CountOf("a"));
    Console.WriteLine(tally.Count);
    var kept := tally.Contains("a");
    Console.WriteLine($"{kept}");
    tally.Increment("b", -3);
    Console.WriteLine(tally.CountOf("b"));
    Console.WriteLine(tally.Count);
    Console.WriteLine(tally.Total);
    tally.Increment("a", -2);
    Console.WriteLine(tally.CountOf("a"));
    Console.WriteLine(tally.Total);
  end Main;
end Program;
)BZL";
    expectOut(src, "0\n1\nTrue\n-3\n2\n-3\n-2\n-5\n");
}

// stdlib §4.20: a key decremented to zero or below "keeps its position";
// iteration is insertion-ordered. b is inserted first, decremented to 0, then
// a is inserted: b stays first, still listed at 0.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_decremented_key_keeps_its_iteration_position) {
    const std::string src = R"BZL(module A8;

public class Program
  public static method Main()
    using var tally := new Counter<string>();
    tally.Increment("b");
    tally.Increment("a");
    tally.Increment("b", -1);
    for var e in tally do
      Console.WriteLine($"{e.Key} {e.Value}");
    end;
  end Main;
end Program;
)BZL";
    expectOut(src, "b 0\na 1\n");
}

// stdlib §4.20 `Remove(key: K): bool;` with stdlib §4 "`Remove`'s result"
// (v0.360): a keyed `Remove(key)` of `Counter<K>` "returns `true` iff it
// removed an element, and `false`, leaving the collection unchanged, when
// nothing matched: ... an absent key"; §4.20: "only `Remove` deletes" a key,
// so a present-at-zero key is removable.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_remove_returns_true_only_when_it_removed) {
    const std::string src = R"BZL(module A9;

public class Program
  public static method Main()
    using var tally := new Counter<string>();
    tally.Increment("a", 2);
    tally.Increment("b", 0);
    var r1 := tally.Remove("a");
    Console.WriteLine($"{r1}");
    Console.WriteLine(tally.Count);
    var r2 := tally.Remove("a");
    var r3 := tally.Remove("zz");
    Console.WriteLine($"{r2}");
    Console.WriteLine($"{r3}");
    Console.WriteLine(tally.Count);
    var r4 := tally.Remove("b");
    Console.WriteLine($"{r4}");
    Console.WriteLine(tally.Count);
    var still := tally.Contains("a");
    Console.WriteLine($"{still}");
    Console.WriteLine(tally.CountOf("a"));
  end Main;
end Program;
)BZL";
    expectOut(src, "True\n1\nFalse\nFalse\n1\nTrue\n0\nFalse\n0\n");
}

// stdlib §4.20 / §4.8: iteration is insertion-ordered "exactly as `Dictionary`
// (§4.8)"; stdlib §4.8: "Removing a key and re-adding it places it at the end
// of the iteration order". a, b, c; Remove(a); Increment(a) gives b, c, a with
// a at 1.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_remove_then_increment_places_the_key_last) {
    const std::string src = R"BZL(module A10;

public class Program
  public static method Main()
    using var tally := new Counter<string>();
    tally.Increment("a", 7);
    tally.Increment("b");
    tally.Increment("c");
    var removed := tally.Remove("a");
    tally.Increment("a");
    for var e in tally do
      Console.WriteLine($"{e.Key} {e.Value}");
    end;
  end Main;
end Program;
)BZL";
    expectOut(src, "b 1\nc 1\na 1\n");
}

// stdlib §4.20 `Clear();` (and stdlib §4.8 "`Clear()` resets the order", which
// `Counter` follows "exactly as `Dictionary`"). After Clear: Count 0, Total 0,
// every key absent; a later insertion order starts afresh (c, then a).
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_clear_empties_the_tally_and_resets_the_order) {
    const std::string src = R"BZL(module A11;

public class Program
  public static method Main()
    using var tally := new Counter<string>();
    tally.Increment("a", 2);
    tally.Increment("b", 3);
    tally.Clear();
    Console.WriteLine(tally.Count);
    Console.WriteLine(tally.Total);
    var hasA := tally.Contains("a");
    Console.WriteLine($"{hasA}");
    Console.WriteLine(tally.CountOf("b"));
    tally.Increment("c");
    tally.Increment("a");
    for var e in tally do
      Console.WriteLine($"{e.Key} {e.Value}");
    end;
  end Main;
end Program;
)BZL";
    expectOut(src, "0\n0\nFalse\n0\nc 1\na 1\n");
}

// stdlib §4.20: `Count: int; // distinct keys currently stored`, `Total: int;
// // sum of all counts`. An empty tally has Count 0 and Total 0 (the empty
// sum); a:2 + b:3 + a:1 gives Count 2, Total 6.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_count_is_distinct_keys_total_is_sum_of_counts) {
    const std::string src = R"BZL(module A12;

public class Program
  public static method Main()
    using var tally := new Counter<string>();
    Console.WriteLine(tally.Count);
    Console.WriteLine(tally.Total);
    tally.Increment("a", 2);
    tally.Increment("b", 3);
    tally.Increment("a", 1);
    Console.WriteLine(tally.Count);
    Console.WriteLine(tally.Total);
  end Main;
end Program;
)BZL";
    expectOut(src, "0\n0\n2\n6\n");
}

// stdlib §4.20 / §4.8: "iteration is **insertion-ordered**, exactly as `Dictionary`
// (§4.8)". Corpus twin: l4_20_0005 (b then a).
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_iteration_is_insertion_ordered) {
    const std::string src = R"BZL(module A13;

public class Program
  public static method Main()
    using var tally := new Counter<string>();
    tally.Increment("b");
    tally.Increment("a");
    tally.Increment("c");
    for var e in tally do
      Console.WriteLine(e.Key);
    end;
  end Main;
end Program;
)BZL";
    expectOut(src, "b\na\nc\n");
}

// stdlib §4.20: "`Increment` on an existing key updates in place and preserves
// its position". a, b, then a again: order stays a, b; a is 2. Corpus twin:
// l4_20_0006.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_increment_on_existing_key_preserves_position) {
    const std::string src = R"BZL(module A14;

public class Program
  public static method Main()
    using var tally := new Counter<string>();
    tally.Increment("a");
    tally.Increment("b");
    tally.Increment("a");
    for var e in tally do
      Console.WriteLine($"{e.Key} {e.Value}");
    end;
  end Main;
end Program;
)BZL";
    expectOut(src, "a 2\nb 1\n");
}

// stdlib §4.20: "`Counter<K>` implements `IEnumerable<DictionaryEntry<K,
// int>>`" (the issue's own conformance spelling, `var e:
// IEnumerable<DictionaryEntry<string, int>> := tally;`). Iterating the
// interface view yields the entries in insertion order.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_conforms_to_ienumerable_of_dictionaryentry_assignment) {
    const std::string src = R"BZL(module B1;

public class Program
  public static method Main()
    using var tally := new Counter<string>();
    tally.Increment("a");
    tally.Increment("b", 2);
    var seq: IEnumerable<DictionaryEntry<string, int>> := tally;
    for var e in seq do
      Console.WriteLine($"{e.Key} {e.Value}");
    end;
  end Main;
end Program;
)BZL";
    expectOut(src, "a 1\nb 2\n");
}

// stdlib §4.20 conformance, observed through a user method whose parameter is
// `IEnumerable<DictionaryEntry<string, int>>` (a borrowed class argument
// converting to the interface it implements, spec §14.2). a:2, b:3, c:1 sum to
// 6.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_conforms_to_ienumerable_of_dictionaryentry_parameter) {
    const std::string src = R"BZL(module B2;

public class Program
  public static method Main()
    using var tally := new Counter<string>();
    tally.Increment("a", 2);
    tally.Increment("b", 3);
    tally.Increment("c");
    Console.WriteLine(Program.SumValues(tally));
  end Main;

  public static method SumValues(entries: IEnumerable<DictionaryEntry<string, int>>): int
    var sum := 0;
    for var e in entries do
      sum := sum + e.Value;
    end;
    return sum;
  end SumValues;
end Program;
)BZL";
    expectOut(src, "6\n");
}

// stdlib §4.20 conformance + stdlib §5 `IEnumerable<T>` operators
// (`OrderByDescending<TKey>(key: (T) -> TKey)`), the way a ranking is read off
// a tally (§4.20 declares no ranking member of its own). a:1, b:3, c:2 ranks
// b, c, a.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_stdlib_5_order_by_descending_ranks_a_tally) {
    const std::string src = R"BZL(module B3;

public class Program
  public static method Main()
    using var tally := new Counter<string>();
    tally.Increment("a");
    tally.Increment("b", 3);
    tally.Increment("c", 2);
    for var e in tally.OrderByDescending(lambda(x) => x.Value) do
      Console.WriteLine($"{e.Key} {e.Value}");
    end;
  end Main;
end Program;
)BZL";
    expectOut(src, "b 3\nc 2\na 1\n");
}

// stdlib §4.20 conformance + stdlib §5 aggregation (`Sum<U>(selector: (T) ->
// U)`, `Max<U>(selector: (T) -> U)`) over `DictionaryEntry<K, int>`. a:2, b:5,
// c:1: the Sum of the values is 8 (and equals `Total`), the Max is 5.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_stdlib_5_sum_and_max_over_the_entries) {
    const std::string src = R"BZL(module B4;

public class Program
  public static method Main()
    using var tally := new Counter<string>();
    tally.Increment("a", 2);
    tally.Increment("b", 5);
    tally.Increment("c");
    Console.WriteLine(tally.Sum(lambda(x) => x.Value));
    Console.WriteLine(tally.Max(lambda(x) => x.Value));
    Console.WriteLine(tally.Total);
  end Main;
end Program;
)BZL";
    expectOut(src, "8\n5\n8\n");
}

// stdlib §4.20: "the key regime is `Dictionary`'s"; stdlib §4.8 / spec §8.3:
// string keys compare by value. A key built at run time ("a" + "b") and the
// literal "ab" are one key.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_string_keys_compare_by_value) {
    const std::string src = R"BZL(module C1;

public class Program
  public static method Main()
    var parts: Array<string> := ["a", "b"];
    var built := parts[0] + parts[1];
    using var tally := new Counter<string>();
    tally.Increment(built);
    tally.Increment("ab");
    Console.WriteLine(tally.CountOf("ab"));
    Console.WriteLine(tally.Count);
  end Main;
end Program;
)BZL";
    expectOut(src, "2\n1\n");
}

// stdlib §4.20: `Counter<K> where K: hashable`; `int` is hashable (spec §3.6).
// 3 twice and 7 once; 5 is absent.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_int_keys) {
    const std::string src = R"BZL(module C2;

public class Program
  public static method Main()
    using var tally := new Counter<int>();
    tally.Increment(3);
    tally.Increment(7);
    tally.Increment(3);
    Console.WriteLine(tally.CountOf(3));
    Console.WriteLine(tally.CountOf(7));
    Console.WriteLine(tally.CountOf(5));
    Console.WriteLine(tally.Total);
  end Main;
end Program;
)BZL";
    expectOut(src, "2\n1\n0\n3\n");
}

// stdlib §4.20 `where K: hashable` over spec §3.6 (hashable: an auto-hashable
// positional record is hashable) and spec §8.3 (positional record: field-by-
// field value equality). Two separately built Point(1, 2) are one key.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_auto_hashable_record_keys_compare_by_value) {
    const std::string src = R"BZL(module C3;

record Point(X: int, Y: int);

public class Program
  public static method Main()
    using var tally := new Counter<Point>();
    tally.Increment(new Point(1, 2));
    tally.Increment(new Point(3, 4));
    tally.Increment(new Point(1, 2));
    Console.WriteLine(tally.CountOf(new Point(1, 2)));
    Console.WriteLine(tally.CountOf(new Point(3, 4)));
    Console.WriteLine(tally.CountOf(new Point(9, 9)));
    Console.WriteLine(tally.Count);
  end Main;
end Program;
)BZL";
    expectOut(src, "2\n1\n0\n2\n");
}

// stdlib §4.20 / §4.8: "the key regime is `Dictionary`'s (class-typed keys are
// borrows)"; spec §8.3 table: a class's default `Equals` is reference
// equality. w1 is counted twice, w2 once; a third widget never counted is
// absent. Both widgets are declared before the tally, so the stored borrows do
// not outlive their sources (spec §28.11 store rule, clause 2).
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_class_keys_are_borrows_compared_by_reference) {
    const std::string src = R"BZL(module C4;

public class Widget
end Widget;

public class Program
  public static method Main()
    using var w1 := new Widget();
    using var w2 := new Widget();
    using var w3 := new Widget();
    using var tally := new Counter<Widget>();
    tally.Increment(w1);
    tally.Increment(w1);
    tally.Increment(w2);
    Console.WriteLine(tally.CountOf(w1));
    Console.WriteLine(tally.CountOf(w2));
    Console.WriteLine(tally.CountOf(w3));
    Console.WriteLine(tally.Count);
  end Main;
end Program;
)BZL";
    expectOut(src, "2\n1\n0\n2\n");
}

// stdlib §4.20: "`where K: hashable` ... an inadmissible key diagnoses at the
// *user's* instantiation site"; spec §3.6 hashable clause (e): a function type
// is not hashable; §3.6 rule 4: the diagnostic names the property.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_hashable_bound_rejects_a_function_type_key) {
    const std::string src = R"BZL(module D1;

public class Program
  public static method Main()
    using var tally := new Counter<(int) -> int>();
  end Main;
end Program;
)BZL";
    expectRejectedAt(src, "new Counter<(int) -> int>()",
                     {"hashable"},
                     {"unresolved type name"});
}

// stdlib §4.20 `where K: hashable` (diagnosed at the user's instantiation
// site) over spec §3.6 hashable clause (a): a positional record whose
// component is a class type is neither auto-hashable (§9.3) nor declares user
// equality, so it is not hashable. The diagnostic names the property and the
// offending argument (§3.6 rule 2).
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_hashable_bound_rejects_a_non_hashable_record_key) {
    const std::string src = R"BZL(module D2;

public class Item
  public V: int := 0;
end Item;

public record Holder(item: Item);

public class Program
  public static method Main()
    using var tally := new Counter<Holder>();
  end Main;
end Program;
)BZL";
    expectRejectedAt(src, "new Counter<Holder>()",
                     {"hashable", "Holder"},
                     {"unresolved type name"});
}

// stdlib §4.20 / spec §14.2 *A type parameter as the type argument*, case 1:
// `Counter<V>` is admitted where `V` carries `where V: hashable` ("A derived-
// property constraint is guaranteed only by `P`'s carrying the same
// constraint"). Distinct count of [a, b, a] is 2; of [1, 1, 1] is 1.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_hashable_constrained_type_parameter_is_an_admitted_key) {
    const std::string src = R"BZL(module D4;

public static class Util
  public static method DistinctCount<V>(items: Array<V>): int where V: hashable
    using var tally := new Counter<V>();
    for var item in items do
      tally.Increment(item);
    end;
    return tally.Count;
  end DistinctCount;
end Util;

public class Program
  public static method Main()
    var xs: Array<string> := ["a", "b", "a"];
    var ys: Array<int> := [1, 1, 1];
    Console.WriteLine(Util.DistinctCount(xs));
    Console.WriteLine(Util.DistinctCount(ys));
  end Main;
end Program;
)BZL";
    expectOut(src, "2\n1\n");
}

// stdlib §1 / §4.8 "Key membership is `Contains(key)`" (v0.360): `ContainsKey` "is
// the inherited .NET alias ... and is not minted on new types — `Counter<K>`
// (§4.20) declares `Contains` alone". Calling `ContainsKey` on a Counter is
// rejected as an unknown member.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_no_containskey_on_counter) {
    const std::string src = R"BZL(module E1;

public class Program
  public static method Main()
    using var tally := new Counter<string>();
    tally.Increment("a");
    var has := tally.ContainsKey("a");
  end Main;
end Program;
)BZL";
    expectRejectedAt(src, "tally.ContainsKey(\"a\")",
                     {"ContainsKey"},
                     {"unresolved type name"});
}

// stdlib §4.20 declares `public constructor();` and no other (unlike
// `Dictionary<K, V>`'s capacity constructors, §4.8): a capacity argument is
// rejected at the construction.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_constructor_takes_no_arguments) {
    const std::string src = R"BZL(module E2;

public class Program
  public static method Main()
    using var tally := new Counter<string>(8);
  end Main;
end Program;
)BZL";
    expectRejectedAt(src, "new Counter<string>(8)",
                     {},
                     {"unresolved type name"});
}

// stdlib §4.20: `Increment` "on an absent key stores the key — a store into
// the tally under language spec §28.11's store rule, as `Dictionary<K,
// V>.Add`'s is"; spec §15.4 (fresh-store rule): "`Counter<K>.Increment`'s key"
// is a single-element store position, and a fresh unbound owned temporary of
// class type there ("a `new` expression") "is a compile error at the store
// site". `tally.Increment(new Widget())` is rejected at that statement.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_increment_key_is_a_store_fresh_temporary_rejected) {
    const std::string src = R"BZL(module F1;

public class Widget
end Widget;

public class Program
  public static method Main()
    using var tally := new Counter<Widget>();
    tally.Increment(new Widget());
  end Main;
end Program;
)BZL";
    expectRejectedAt(src, "tally.Increment(new Widget())",
                     {},
                     {"unresolved type name"});
}

// stdlib §4.20 (`Increment` is a store into the tally under spec §28.11's
// store rule) + spec §28.11 *Storing a borrow* clause 2: a borrow of a scope-
// bound binding stored into a collection that is "a local of strictly wider
// scope" is rejected at the store site. `w` is declared in the loop body, the
// tally outside it.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_increment_key_is_a_store_scope_bound_borrow_rejected) {
    const std::string src = R"BZL(module F2;

public class Widget
end Widget;

public class Program
  public static method Main()
    using var tally := new Counter<Widget>();
    for var i in 0..1 do
      using var w := new Widget();
      tally.Increment(w);
    end;
  end Main;
end Program;
)BZL";
    expectRejectedAt(src, "tally.Increment(w)",
                     {},
                     {"unresolved type name"});
}

// stdlib §4.20: `CountOf` is "not `pure`: compares via K's equality (§22.15's
// line ...)"; spec §22.15: the compiler "rejects, inside a pure body, any call
// whose statically resolved declaration is not pure". A `pure` method calling
// `CountOf` is rejected at the call.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_countof_is_not_pure) {
    const std::string src = R"BZL(module G1;

public static class Probe
  public static pure method Peek(c: Counter<string>): int => c.CountOf("a");
end Probe;

public class Program
  public static method Main()
    using var tally := new Counter<string>();
    Console.WriteLine(Probe.Peek(tally));
  end Main;
end Program;
)BZL";
    expectRejectedAt(src, "c.CountOf(\"a\")",
                     {"CountOf"},
                     {"unresolved type name"});
}

// stdlib §4.20 (the `CountOf` comment: "the same reason Contains is not pure")
// + spec §22.15: a `pure` method calling `Contains` is rejected at the call.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_contains_is_not_pure) {
    const std::string src = R"BZL(module G2;

public static class Probe
  public static pure method Has(c: Counter<string>): bool => c.Contains("a");
end Probe;

public class Program
  public static method Main()
    using var tally := new Counter<string>();
    var h := Probe.Has(tally);
  end Main;
end Program;
)BZL";
    expectRejectedAt(src, "c.Contains(\"a\")",
                     {"Contains"},
                     {"unresolved type name"});
}

// stdlib §4.20: `public pure readonly property Count: int;` and `public pure
// readonly property Total: int;`; spec §22.15: a pure body may call pure
// members and read reachable state. A `pure` method reading both is accepted
// and returns Count + Total for counts {a: 2, b: 3}: Count is 2, Total is 5,
// so 7.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_count_and_total_are_pure_properties) {
    const std::string src = R"BZL(module G3;

public static class Probe
  public static pure method Shape(c: Counter<string>): int => c.Count + c.Total;
end Probe;

public class Program
  public static method Main()
    using var tally := new Counter<string>();
    tally.Increment("a", 2);
    tally.Increment("b", 3);
    Console.WriteLine(Probe.Shape(tally));
  end Main;
end Program;
)BZL";
    expectOut(src, "7\n");
}

// stdlib §4.20 *Sendability*: "`Counter<string>` is sendable"; stdlib §6.8:
// the `owned` row `Spawn<A>(entry: (owned A) -> (), owned arg: A) where A:
// sendable, class` is how a class instance crosses; issue #3848's note:
// `Domain.Spawn(Work, move tally)` with `tally: owned Counter<string>` is
// admitted. The spawned domain reads the count 3 and prints it.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_counter_of_string_is_sendable_spawn_owned_argument) {
    const std::string src = R"BZL(module H1;

public class Program
  public static method Work(owned c: Counter<string>)
    Console.WriteLine(c.CountOf("a"));
  end Work;

  public static async method Main(): Task
    var tally := new Counter<string>();
    tally.Increment("a", 3);
    using var t := Domain.Spawn(Work, move tally);
    await t;
  end Main;
end Program;
)BZL";
    expectOut(src, "3\n");
}

// stdlib §4.20 *Sendability*: "`Counter<string>` is sendable" (spec §30.14;
// stdlib §6.9 `Channel<T> where T: sendable`). Corpus twin: l4_20_0007 (an
// accept-only row). The program sends a tally through a channel and compiles
// and runs cleanly.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_counter_of_string_is_sendable_channel_element) {
    const std::string src = R"BZL(module H2;

import System.Threading;

public class Program
  public static method Main()
    using var ch := new Channel<Counter<string>>();
    using var tx := ch.NewSender();
    var tally := new Counter<string>();
    tally.Increment("a");
    tx.Send(move tally);
    Console.WriteLine("sent");
  end Main;
end Program;
)BZL";
    expectOut(src, "sent\n");
}

// stdlib §4.20 *Sendability*: "a `Counter<K>` at a class- or interface-typed
// `K` carries borrows and is not [sendable]". Corpus twin: l4_20_0008, which
// is vacuous today (it matches only the cascade line for the unresolved type);
// this row also requires that the compiler resolved `Counter` (no "unresolved
// type name").
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_counter_of_class_key_is_not_sendable_channel_element) {
    const std::string src = R"BZL(module H3;

import System.Threading;

public class Widget
end Widget;

public class Program
  public static method Main()
    using var ch := new Channel<Counter<Widget>>();
  end Main;
end Program;
)BZL";
    expectRejectedAt(src, "new Channel<Counter<Widget>>()",
                     {"sendable", "Counter"},
                     {"unresolved type name"});
}

// stdlib §4.20 *Sendability* (a class-keyed `Counter<K>` is not sendable) at
// the `owned` Spawn row of stdlib §6.8 (`where A: sendable, class`; "diagnosed
// at the caller's site naming the failing component"): `Domain.Spawn(Work,
// move tally)` over a `Counter<Widget>` is rejected at the call.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_counter_of_class_key_is_not_sendable_spawn_argument) {
    const std::string src = R"BZL(module H4;

public class Widget
end Widget;

public class Program
  public static method Work(owned c: Counter<Widget>)
    Console.WriteLine(c.Count);
  end Work;

  public static async method Main(): Task
    using var w := new Widget();
    var tally := new Counter<Widget>();
    tally.Increment(w);
    using var t := Domain.Spawn(Work, move tally);
    await t;
  end Main;
end Program;
)BZL";
    expectRejectedAt(src, "Domain.Spawn(Work, move tally)",
                     {"sendable"},
                     {"unresolved type name"});
}

// stdlib §4.20: "Trivial-dispose — the tally's backing state is intrinsic,
// part of the instance's single allocation released by its one compiler-
// inserted free (spec §28.9)"; stdlib §1 intrinsic-backing device. 300 tallies
// of 40 string keys each (growth, Remove, Clear) under the ASan/LSan oracle:
// no leak, no double free. Total check: 300 * 40 = 12000 increments, 300 * (40
// - 5) distinct keys kept = 10500 keys.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_trivial_dispose_backing_is_freed_with_the_instance_using_var) {
    const std::string src = R"BZL(module I1;

public class Program
  public static method Main()
    var kept := 0;
    for var round in 0..299 do
      using var tally := new Counter<string>();
      for var i in 0..39 do
        tally.Increment($"key{i}");
      end;
      for var i in 0..4 do
        var gone := tally.Remove($"key{i}");
      end;
      kept := kept + tally.Count;
      if round mod 100 = 0 then
        tally.Clear();
        kept := kept + tally.Count;
      end;
    end;
    Console.WriteLine(kept);
  end Main;
end Program;
)BZL";
    expectOutChecked(src, "10500\n");
}

// stdlib §4.20 trivial-dispose (spec §28.9: "compiler-freed at their owner's
// release point"): a `Counter<int>` bound with plain `var` (no `using`) needs
// no disposal call and is freed once at scope end under the ASan/LSan oracle.
// 400 rounds of 60 int keys: Total per round is 60.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_trivial_dispose_backing_is_freed_with_the_instance_plain_var) {
    const std::string src = R"BZL(module I2;

public class Program
  public static method Main()
    var total := 0;
    for var round in 0..399 do
      var tally := new Counter<int>();
      for var i in 0..59 do
        tally.Increment(i);
      end;
      total := total + tally.Total;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
)BZL";
    expectOutChecked(src, "24000\n");
}

// spec §2.2 (v0.360, the *Collisions* paragraph): "a non-generic `Counter` and
// the always-available `Counter<K>` are two names, neither colliding with nor
// shadowing the other (so a file importing a library's `Counter` uses both
// `Counter.Bump()` and `Counter<string>`)". Here the non-generic `Counter` is
// declared in the current module.
BEZEL_TEST(counter_spec_4_20_8472, spec_4_20_non_generic_counter_and_counter_of_k_are_two_names) {
    const std::string src = R"BZL(module J1;

public class Counter
  public Hits: int := 0;
  public method Bump()
    Hits := Hits + 1;
  end Bump;
end Counter;

public class Program
  public static method Main()
    using var c := new Counter();
    c.Bump();
    c.Bump();
    using var tally := new Counter<string>();
    tally.Increment("a", 5);
    Console.WriteLine(c.Hits);
    Console.WriteLine(tally.CountOf("a"));
  end Main;
end Program;
)BZL";
    expectOut(src, "2\n5\n");
}

// spec §26.4 (v0.360): "`extension OwningArray<T>` is a compile error naming
// the constraint and `T`, ... and `extension Counter<K>` likewise states
// `where K: hashable`". An `extension Counter<K>` with no `where` clause is
// rejected at the head, naming `hashable` and `K`.
BEZEL_TEST(counter_spec_4_20_8472, spec_6_extension_counter_requires_the_hashable_bound) {
    const std::string src = R"BZL(module K1;

extension Counter<K>
  public method Bump(key: K)
    this.Increment(key);
  end Bump;
end;

public class Program
  public static method Main()
    using var tally := new Counter<string>();
    tally.Bump("a");
  end Main;
end Program;
)BZL";
    expectRejectedAt(src, "extension Counter<K>",
                     {"hashable", "K"},
                     {"unresolved type name"});
}

// spec §26.4 (v0.360): `extension Counter<K> where K: hashable` is the
// admitted form; its members are generic methods over the block parameter,
// bound by the receiver. The extension method calls the declared `Increment`
// twice on its receiver: a gets 2.
BEZEL_TEST(counter_spec_4_20_8472, spec_6_extension_counter_where_k_hashable_adds_a_member) {
    const std::string src = R"BZL(module K2;

extension Counter<K> where K: hashable
  public method IncrementTwice(key: K)
    this.Increment(key);
    this.Increment(key);
  end IncrementTwice;
end;

public class Program
  public static method Main()
    using var tally := new Counter<string>();
    tally.IncrementTwice("a");
    Console.WriteLine(tally.CountOf("a"));
  end Main;
end Program;
)BZL";
    expectOut(src, "2\n");
}
