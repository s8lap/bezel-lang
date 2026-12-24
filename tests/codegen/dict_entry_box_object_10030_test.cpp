// #10030: a `DictionaryEntry<K, V>` boxes like every other record.
//
// stdlib §4.8: `public record DictionaryEntry<K, V>(Key: K, Value: V);`. A
// record is a value type, so where `Object` is expected the entry is boxed
// (spec §8.6, v0.368) and the box answers for the entry: its type tests
// (§12.7, §19.3), its rendering (§9.1), and the strings and function values it
// holds (§37.8 *Held while referenced*, v0.376).
//
// The compiler models the entry without a declaration, and the boxing code
// read declarations only: the raw `{K, V}` struct was stored where a box
// pointer belongs.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAotChecked;
using bezel::test::runAotCheckedLenient;
using bezel::test::runAotModules;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) out += d.message + '\n';
    return out;
}

// The program printed `out` and exited normally, with no sanitizer report of
// any kind: no use after free, no leak (one box is made per iteration, 200 of
// them, so a reference the box keeps shows as one), no over-release.
void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// The program printed `out` and freed nothing it still read. For the rows that
// ask what a box IS: a callee that tests its `Object` parameter's type is taken
// to keep the box, which then leaks whatever it holds, an `int` too.
void expectPrints(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

std::string program(const std::string& main, const std::string& members = "") {
    return "module P10030;\nimport System;\nimport System.Collections;\n"
           "record R(s: string, n: int);\n"
           "choice Shape\n  Text(s: string),\n  Num(n: int);\nend Shape;\n"
           "public class C\n  public x: int;\nend C;\n"
           "public class Program\n" + members +
           "  public static method Main(): int\n" + main +
           "    return 0;\n  end Main;\nend Program;\n";
}

// The entry of a dictionary that dies before its box is read.
JitResult boxedEntry(const std::string& valueType, const std::string& add) {
    return runAotChecked(program(
               "    var o: Object := \"\";\n"
               "    for var i in 0..<200 do\n"
               "      var d := new Dictionary<int, " + valueType + ">();\n"
               "      " + add + "\n"
               "      for var e in d do o := e; end for;\n"
               "    end for;\n"
               "    Console.WriteLine(o is DictionaryEntry<int, " + valueType +
               ">);\n    Console.WriteLine(o);\n"));
}

}  // namespace

// The issue's program: the box is the entry, not its key.
BEZEL_TEST(dict_entry_box_object_10030, entry_boxes_as_itself_spec_8_6) {
    expectClean(runAotChecked(program(R"BZL(
    var d := new Dictionary<int, int>(); d.Add(7, 9);
    var entries := 0; var keys := 0; var text := "";
    for var k in 0..<200 do
      for var e in d do
        var o: Object := e;
        var u := o as DictionaryEntry<int, int>;
        if u is not null then entries := entries + u.Value; end if;
        if o is int then keys := keys + 1; end if;
        text := o.ToString();
      end for;
    end for;
    Console.WriteLine($"{entries} {keys} {text}");
)BZL")), "1800 0 DictionaryEntry(Key: 7, Value: 9)\n");
}

// The box owns what the entry holds, whatever kind of value that is.
BEZEL_TEST(dict_entry_box_object_10030, string_value_outlives_its_source_spec_28_9) {
    expectClean(boxedEntry("string", "d.Add(i, $\"v{i}\");"),
                "True\nDictionaryEntry(Key: 199, Value: v199)\n");
}

BEZEL_TEST(dict_entry_box_object_10030, record_value_outlives_its_source_spec_28_9) {
    expectClean(boxedEntry("R", "d.Add(i, new R($\"r{i}\", i));"),
                "True\nDictionaryEntry(Key: 199, Value: R(s: r199, n: 199))\n");
}

BEZEL_TEST(dict_entry_box_object_10030, nullable_choice_value_outlives_its_source_spec_35_9) {
    expectClean(boxedEntry("Shape?", "d.Add(i, Shape.Text($\"c{i}\"));"),
                "True\nDictionaryEntry(Key: 199, Value: Shape.Text(s: c199))\n");
}

BEZEL_TEST(dict_entry_box_object_10030, inline_array_value_outlives_its_source_spec_15_1) {
    expectClean(runAotChecked(program(R"BZL(
    var o: Object := "";
    for var i in 0..<200 do
      var a: [2]string := [$"a{i}", $"b{i}"];
      var d := new Dictionary<int, [2]string>();
      d.Add(i, a);
      for var e in d do o := e; end for;
    end for;
    var u := o as DictionaryEntry<int, [2]string>;
    if u is not null then Console.WriteLine(u.Value[1]); end if;
)BZL")), "b199\n");
}

// Inside a generic body the box is of the instantiation's entry (§14.1): it
// passes that type's tests and no other's.
BEZEL_TEST(dict_entry_box_object_10030, generic_body_boxes_the_instantiation_spec_14_1) {
    expectPrints(runAotCheckedLenient(program(R"BZL(
    var s := new Dictionary<string, int>(); s.Add($"k{1}", 1);
    var n := new Dictionary<int, int>(); n.Add(4, 1);
    Console.WriteLine(Describe<string, int>(s));
    Console.WriteLine(Describe<int, int>(n));
)BZL", R"BZL(
  static method Describe<K, V>(d: Dictionary<K, V>): string
    var text := "";
    for var e in d do
      var o: Object := e;
      text := $"{o} {IsStringInt(o)} {(KeyOf<string, int>(o, "no"))}";
    end for;
    return text;
  end Describe;
  static method IsStringInt(o: Object): bool
    return o is DictionaryEntry<string, int>;
  end IsStringInt;
  static method KeyOf<K, V>(o: Object, other: K): K
    var u := o as DictionaryEntry<K, V>;
    if u is not null then return u.Key; end if;
    return other;
  end KeyOf;
)BZL")),
                 "DictionaryEntry(Key: k1, Value: 1) True k1\n"
                 "DictionaryEntry(Key: 4, Value: 1) False no\n");
}

// §8.6: "The nullable wrapper is stripped during boxing."
BEZEL_TEST(dict_entry_box_object_10030, nullable_entry_boxes_as_the_entry_spec_8_6) {
    expectClean(runAotChecked(program(R"BZL(
    var o: Object? := null;
    for var i in 0..<200 do
      var d := new Dictionary<string, int>(); d.Add($"k{i}", i);
      for var e in d do
        var n: DictionaryEntry<string, int>? := e;
        o := n;
      end for;
    end for;
    if o is not null then Console.WriteLine(o); end if;
    Console.WriteLine(o is DictionaryEntry<string, int>?);
)BZL")), "DictionaryEntry(Key: k199, Value: 199)\nTrue\n");
}

// `d.Add(i, e)` copies a loop variable whole, which leaks its strings (#9543,
// see dict_entry_loop_copy_10030); this row asks for the output and for no
// memory error.
BEZEL_TEST(dict_entry_box_object_10030, nested_entry_outlives_its_source_spec_28_9) {
    expectPrints(runAotCheckedLenient(program(R"BZL(
    var o: Object := "";
    for var i in 0..<200 do
      var inner := new Dictionary<int, string>(); inner.Add(i, $"v{i}");
      var d := new Dictionary<int, DictionaryEntry<int, string>>();
      for var e in inner do d.Add(i, e); end for;
      for var e in d do o := e; end for;
    end for;
    Console.WriteLine(o);
)BZL")),
                "DictionaryEntry(Key: 199, Value: "
                "DictionaryEntry(Key: 199, Value: v199))\n");
}

// The loop variable of a string-keyed dictionary, boxed in its turn: into a
// local, an outer variable and a parameter. The box holds the only references
// that are needed, so nothing is left after 200 turns.
BEZEL_TEST(dict_entry_box_object_10030, loop_variable_boxed_in_its_turn_spec_37_8) {
    expectClean(runAotChecked(program(R"BZL(
    var o: Object := ""; var n := 0;
    for var i in 0..<200 do
      var d := new Dictionary<string, string>(); d.Add($"k{i}", $"v{i}");
      for var e in d do
        var q: Object := e; o := e;
        n := n + q.ToString().Length - Size(e);
      end for;
    end for;
    Console.WriteLine($"{o} {n}");
)BZL", R"BZL(
  static method Size(o: Object): int => o.ToString().Length;
)BZL")), "DictionaryEntry(Key: k199, Value: v199) 0\n");
}

// #10881's copies, boxed after the dictionary has died: the box reads every
// string of the entry. A whole copy leaks its strings (#9543), so these ask
// for the output and for no memory error.
BEZEL_TEST(dict_entry_box_object_10030, boxed_copy_of_the_loop_variable_spec_41_1) {
    expectPrints(runAotCheckedLenient(program(R"BZL(
    var text := "";
    for var i in 0..<200 do
      var b := new DictionaryEntry<string, string>("", "");
      var q := new Queue<DictionaryEntry<string, string>>();
      if i >= 0 then
        var d := new Dictionary<string, string>(); d.Add($"k{i}", $"v{i}");
        for var e in d do b := e; q.Enqueue(e); end for;
      end if;
      var o: Object := b; var p: Object := q.Dequeue(); var r: Object := Pick(i);
      text := $"{o}\n{p}\n{r}";
    end for;
    Console.WriteLine(text);
)BZL", R"BZL(
  static method Pick(i: int): DictionaryEntry<int, string>
    var d := new Dictionary<int, string>(); d.Add(i, $"v{i}");
    for var e in d do return e; end for;
    return new DictionaryEntry<int, string>(0, "");
  end Pick;
)BZL")),
                 "DictionaryEntry(Key: k199, Value: v199)\n"
                 "DictionaryEntry(Key: k199, Value: v199)\n"
                 "DictionaryEntry(Key: 199, Value: v199)\n");
}

// stdlib §5, `Aggregate(seed, fold)`: "an empty source returns the seed
// itself". A loop variable passed as the seed comes back as a raw copy, also
// from an Array, whose other members keep none.
BEZEL_TEST(dict_entry_box_object_10030, boxed_aggregate_seed_spec_41_1) {
    expectPrints(runAotCheckedLenient(program(R"BZL(
    var text := "";
    for var i in 0..<200 do
      var b := new DictionaryEntry<string, string>("", "");
      var a := new Array<DictionaryEntry<string, string>>();
      if i >= 0 then
        var d := new Dictionary<string, string>(); d.Add($"k{i}", $"v{i}");
        for var e in d do
          b := a.Aggregate(e, lambda(s: DictionaryEntry<string, string>,
                                     x: DictionaryEntry<string, string>) => x);
        end for;
      end if;
      var o: Object := b;
      text := $"{o}";
    end for;
    Console.WriteLine(text);
)BZL")), "DictionaryEntry(Key: k199, Value: v199)\n");
}

// The entry that a LINQ terminal takes out of a dictionary, boxed after the
// dictionary has died.
BEZEL_TEST(dict_entry_box_object_10030, boxed_terminal_result_spec_41_1) {
    expectPrints(runAotCheckedLenient(program(R"BZL(
    var text := "";
    for var i in 0..<200 do
      var a: Object := ""; var b: Object := "";
      if i >= 0 then
        var d := new Dictionary<string, int>(); d.Add($"k{i}", i); d.Add($"l{i}", 0);
        a := d.OrderByDescending(lambda(x) => x.Value).First();
        b := d.Where(lambda(x) => x.Value = 0).First();
      end if;
      text := $"{a}\n{b}";
    end for;
    Console.WriteLine(text);
)BZL")), "DictionaryEntry(Key: k199, Value: 199)\n"
                 "DictionaryEntry(Key: l199, Value: 0)\n");
}

// §9.7: an entry that holds a borrow, at any depth, is borrow-bearing, and
// §8.6 refuses to box it.
BEZEL_TEST(dict_entry_box_object_10030, borrow_bearing_entry_does_not_box_spec_9_7) {
    auto r = runAotChecked(program(R"BZL(
    using var c := new C();
    var inner := new Dictionary<int, C>(); inner.Add(1, c);
    var d := new Dictionary<int, DictionaryEntry<int, C>>();
    for var e in inner do d.Add(1, e); end for;
    for var e in d do
      var o: Object := e;
    end for;
)BZL"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "borrow-bearing"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "may not be converted to `Object`"));
}

// §2.8.3 rule 4: the entry type has one runtime identity in the program.
BEZEL_TEST(dict_entry_box_object_10030, entry_box_has_one_identity_across_modules_spec_2_8_3) {
    expectPrints(runAotModules({{"L10030", R"BZL(module L10030;
import System;
import System.Collections;
public class Box
  public static method IsStringInt(o: Object): bool
    return o is DictionaryEntry<string, int>;
  end IsStringInt;
  public static method IsIntInt(o: Object): bool
    return o is DictionaryEntry<int, int>;
  end IsIntInt;
  public static method EqualsMine(o: Object): bool
    var d := new Dictionary<string, int>(); d.Add($"{"a"}", 1);
    var same := false;
    for var e in d do
      var mine: Object := e;
      same := mine.Equals(o);
    end for;
    return same;
  end EqualsMine;
end Box;
)BZL"},
                                {"P10030X", R"BZL(module P10030X;
import System;
import System.Collections;
import L10030;
public class Program
  public static method Main(): int
    var d := new Dictionary<string, int>(); d.Add("a", 1);
    for var e in d do
      Console.WriteLine($"{Box.IsStringInt(e)} {Box.IsIntInt(e)} {Box.EqualsMine(e)}");
    end for;
    return 0;
  end Main;
end Program;
)BZL"}},
                               "P10030X"),
                 "True False True\n");
}

// §19.3: a typed pattern tests and unboxes the entry.
BEZEL_TEST(dict_entry_box_object_10030, typed_pattern_binds_the_entry_spec_19_3) {
    expectPrints(runAotCheckedLenient(program(R"BZL(
    var d := new Dictionary<string, int>(); d.Add($"k{1}", 40);
    for var e in d do
      var o: Object := e;
      Console.WriteLine((case o of
        var x: DictionaryEntry<int, int> => 100,
        var x: DictionaryEntry<string, int> => x.Value + x.Key.Length,
        _ => 0));
    end for;
)BZL")), "42\n");
}

// §21.10: the entries of two local records of one name are entries of two
// types. Each renders, tests and releases as its own.
BEZEL_TEST(dict_entry_box_object_10030, entries_of_local_records_of_one_name_spec_21_10) {
    expectClean(runAotChecked(R"BZL(module P10030L;
import System;
import System.Collections;
public class Program
  static method A(i: int): string
    record Lr(n: int, m: long, a: string);
    var d := new Dictionary<int, Lr>(); d.Add(1, new Lr(i, 7L, $"a{i}"));
    var r := "";
    for var e in d do
      var o: Object := e;
      var mine := o is DictionaryEntry<int, Lr>;
      r := $"{o} {mine}";
    end for;
    return r;
  end A;
  static method B(i: int): string
    record Lr(a: string, b: string);
    var d := new Dictionary<int, Lr>(); d.Add(1, new Lr($"b{i}", $"c{i}"));
    var r := "";
    for var e in d do
      var o: Object := e;
      var mine := o is DictionaryEntry<int, Lr>;
      r := $"{o} {mine}";
    end for;
    return r;
  end B;
  public static method Main(): int
    var a := ""; var b := "";
    for var i in 0..<200 do a := A(i); b := B(i); end for;
    Console.WriteLine(a); Console.WriteLine(b);
    return 0;
  end Main;
end Program;
)BZL"), "DictionaryEntry(Key: 1, Value: Lr(n: 199, m: 7, a: a199)) True\n"
                "DictionaryEntry(Key: 1, Value: Lr(a: b199, b: c199)) True\n");
}

// §21.10 with §2.8.3 rule 4: the local record of a generic's body is one type
// in the module that declares the generic and in the one that compiles the body
// again, and the `Lr` of the sibling method is another.
BEZEL_TEST(dict_entry_box_object_10030, local_record_entry_has_one_identity_across_modules_spec_2_8_3) {
    expectPrints(runAotModules({{"L10030L", R"BZL(module L10030L;
import System;
import System.Collections;
public class Bag<T>
  public method First(o: Object?): Object
    record Lr(n: int, a: string);
    if o is DictionaryEntry<int, Lr> then return "mine"; end if;
    var d := new Dictionary<int, Lr>(); d.Add(1, new Lr(4, "x"));
    var r: Object := "";
    for var e in d do r := e; end for;
    return r;
  end First;
  public method Second(): Object
    record Lr(a: string, b: string);
    var d := new Dictionary<int, Lr>(); d.Add(1, new Lr("p", "q"));
    var r: Object := "";
    for var e in d do r := e; end for;
    return r;
  end Second;
end Bag;
public class Own
  public static method First(o: Object?): Object
    using var b := new Bag<int>();
    return b.First(o);
  end First;
end Own;
)BZL"},
                                {"P10030M", R"BZL(module P10030M;
import System;
import L10030L;
public class Program
  public static method Main(): int
    using var b := new Bag<int>();
    Console.WriteLine(b.Second());
    Console.WriteLine(b.First(b.Second()));
    Console.WriteLine(b.First(Own.First(null)));
    Console.WriteLine(Own.First(b.First(null)));
    return 0;
  end Main;
end Program;
)BZL"}}, /*entry=*/"P10030M"), "DictionaryEntry(Key: 1, Value: Lr(a: p, b: q))\n"
                "DictionaryEntry(Key: 1, Value: Lr(n: 4, a: x))\nmine\nmine\n");
}
