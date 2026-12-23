// #10030: a copy of a dictionary's loop variable keeps the strings it holds.
//
// §41.1 *The element slot policy* (v0.376), indexer-get / default iteration:
// "copy out (a runtime-managed reference the copy holds — a
// `DictionaryEntry<string, V>`'s `Key` — keeps §37.8's unbounded lifetime
// through every later mutation or disposal of the collection)".
//
// The loop rebuilds the key once per turn and released it at the turn's end,
// and a raw copy of the entry took no reference: every program below read a
// released string. No holder of a record gives its strings back yet (#9543),
// so a whole copy leaks, as the copy of a user record does; these rows ask for
// the output and for no memory error.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::JitResult;
using bezel::test::runAotChecked;
using bezel::test::runAotCheckedLenient;

namespace {

void expectOutput(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// `turn` runs 200 times over the string-keyed dictionary `d` of one entry,
// {"key", "value"}, which dies with the turn.
std::string program(const std::string& turn, const std::string& members = "") {
    return "module P10030Copy;\nimport System;\nimport System.Collections;\n"
           "record W(k: string, n: int);\n"
           "record Held(e: DictionaryEntry<string, string>, n: int);\n"
           "public class Keeper\n"
           "  public E: DictionaryEntry<string, string> :=\n"
           "    new DictionaryEntry<string, string>(\"\", \"\");\n"
           "end Keeper;\n"
           "public class Program\n" + members +
           "  static method Fill(i: int): owned Dictionary<string, string>\n"
           "    var d := new Dictionary<string, string>();\n"
           "    d.Add($\"key{i mod 1}\", $\"value{i mod 1}\");\n"
           "    return d;\n  end Fill;\n"
           "  public static method Main(): int\n    var n := 0;\n"
           "    for var i in 0..<200 do\n" + turn +
           "    end for;\n    Console.WriteLine(n);\n"
           "    return 0;\n  end Main;\nend Program;\n";
}

}  // namespace

// Assigned to a variable of the enclosing method, directly and through a local
// of the turn.
BEZEL_TEST(dict_entry_loop_copy_10030, assigned_copy_spec_41_1) {
    expectOutput(runAotCheckedLenient(program(R"BZL(
      var a := new DictionaryEntry<string, string>("", "");
      var b := a;
      if i >= 0 then
        var d := Fill(i);
        for var e in d do a := e; var c := e; b := c; end for;
      end if;
      n := n + a.Key.Length + a.Value.Length + b.Key.Length + b.Value.Length;
)BZL")), "4000\n");
}

// Kept by a field, a record component, a collection and a lambda's cell.
BEZEL_TEST(dict_entry_loop_copy_10030, kept_copy_spec_41_1) {
    expectOutput(runAotCheckedLenient(program(R"BZL(
      using var k := new Keeper();
      var h := new Held(k.E, 0);
      var q := new Queue<DictionaryEntry<string, string>>();
      var f: () -> int := lambda() => 0;
      if i >= 0 then
        var d := Fill(i);
        for var e in d do
          k.E := e; h := new Held(e, i); q.Enqueue(e);
          var c := e; f := lambda() => c.Key.Length;
        end for;
      end if;
      n := n + k.E.Key.Length + h.e.Value.Length + q.Dequeue().Key.Length + f();
)BZL")), "3600\n");
}

// Returned, in a generic body too, and the strings of a value returned out of
// the entry: the dictionary that owned them has died with the method.
BEZEL_TEST(dict_entry_loop_copy_10030, returned_copy_spec_41_1) {
    expectOutput(runAotCheckedLenient(program(R"BZL(
      n := n + One(i).Key.Length + Value(i).k.Length;
      var d := Fill(i);
      n := n + Last<string, string>(d).Key.Length;
)BZL", R"BZL(
  static method One(i: int): DictionaryEntry<string, string>
    var d := Fill(i);
    for var e in d do return e; end for;
    return new DictionaryEntry<string, string>("", "");
  end One;
  static method Value(i: int): W
    var d := new Dictionary<int, W>(); d.Add(i, new W($"held{i mod 1}", i));
    for var e in d do return e.Value; end for;
    return new W("", 0);
  end Value;
  static method Last<K, V>(d: Dictionary<K, V>): DictionaryEntry<K, V>
    for var e in d do return e; end for;
    throw new InvalidOperationException("empty");
  end Last;
)BZL")), "2600\n");
}

// Control: a loop that reads the entry, copies it for the turn only, or lends
// it to a method that does not keep it takes no reference and leaks nothing.
BEZEL_TEST(dict_entry_loop_copy_10030, entry_read_in_the_turn_is_clean_spec_41_1) {
    const JitResult r = runAotChecked(program(R"BZL(
      var d := Fill(i);
      for var e in d do
        const c := e;
        if c = e then n := n + e.Key.Length + c.Value.Length + Size(e); end if;
      end for;
)BZL", R"BZL(
  static method Size(e: DictionaryEntry<string, string>): int =>
    e.Key.Length + e.Value.Length;
)BZL"));
    expectOutput(r, "4000\n");
}
