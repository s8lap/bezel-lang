// #10030: the entry that a LINQ terminal takes out of a dictionary's pipeline
// keeps its key.
//
// §41.1 *The element slot policy* (v0.376): an entry copied out of a
// collection holds its `Key` with §37.8's unbounded lifetime. A pipeline over
// a `Dictionary<string, V>` rebuilds the keys and gives them back when the
// terminal has drained it (stdlib §5), so `d.Where(p).First().Key`, and every
// callback of a terminal that read `x.Key`, read a released string. The
// terminal's snapshot now holds a reference to each key, and the entry that
// goes out takes its own. That one leaks: no holder of a record gives its
// strings back yet (#9543).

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

// `turn` runs 200 times over `d`, {"one": 1, "three": 3}. `P` admits both
// entries, `Q` the second and `Z` none.
std::string program(const std::string& turn) {
    return R"BZL(module P10030Linq;
import System;
import System.Collections;
public class Program
  static method P(x: DictionaryEntry<string, int>): bool => x.Value > 0;
  static method Q(x: DictionaryEntry<string, int>): bool => x.Value > 1;
  static method Z(x: DictionaryEntry<string, int>): bool => x.Value > 3;
  public static method Main(): int
    var n := 0;
    for var i in 0..<200 do
      var d := new Dictionary<string, int>();
      d.Add($"one{""}", 1); d.Add($"three{""}", 3);
)BZL" + turn + R"BZL(
    end for;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
)BZL";
}

}  // namespace

BEZEL_TEST(linq_entry_out_key_10030, terminal_returns_entry_stdlib_5) {
    expectOutput(runAotCheckedLenient(program(R"BZL(
      n := n + d.Where(P).First().Key.Length + d.Where(P).Last().Key.Length
        + d.Where(Q).Single().Key.Length + d.Where(P).ElementAt(1).Key.Length
        + d.Where(P).First(Q).Key.Length + d.Where(P).Last(Q).Key.Length
        + d.Where(P).Single(Q).Key.Length;
      var top := d.OrderByDescending(
        lambda(x: DictionaryEntry<string, int>) => x.Value).First();
      n := n + top.Key.Length;
)BZL")), "7600\n");
}

BEZEL_TEST(linq_entry_out_key_10030, terminal_returns_nullable_entry_stdlib_5) {
    expectOutput(runAotCheckedLenient(program(R"BZL(
      n := n + (d.Where(P).FirstOrNull()?.Key?.Length ?? 0)
        + (d.Where(P).LastOrNull()?.Key?.Length ?? 0)
        + (d.Where(Q).SingleOrNull()?.Key?.Length ?? 0)
        + (d.Where(P).ElementAtOrNull(1)?.Key?.Length ?? 0)
        + (d.Where(P).FirstOrNull(Q)?.Key?.Length ?? 0)
        + (d.Where(P).LastOrNull(Q)?.Key?.Length ?? 0)
        + (d.Where(P).SingleOrNull(Q)?.Key?.Length ?? 0);
      if d.Where(Z).FirstOrNull() is null then n := n + 1; end if;
      if d.Where(P).FirstOrNull(Z) is null then n := n + 1; end if;
)BZL")), "7000\n");
}

BEZEL_TEST(linq_entry_out_key_10030, aggregate_returns_entry_stdlib_5) {
    expectOutput(runAotCheckedLenient(program(R"BZL(
      var top := d.Where(P).Aggregate(new DictionaryEntry<string, int>("", 0),
        lambda(a: DictionaryEntry<string, int>, x: DictionaryEntry<string, int>)
          => (if x.Value > a.Value then x else a));
      n := n + top.Key.Length;
)BZL")), "1000\n");
}

// No entry leaves these terminals, so nothing leaks: the callbacks read live
// keys, and a terminal that throws gives its snapshot back (§37.5).
BEZEL_TEST(linq_entry_out_key_10030, terminal_keeps_no_key_stdlib_5) {
    expectOutput(runAotChecked(program(R"BZL(
      n := n + d.Where(P).Count(
        lambda(x: DictionaryEntry<string, int>) => x.Key.Length > 3);
      n := n + d.Where(P).Sum(
        lambda(x: DictionaryEntry<string, int>) => x.Key.Length);
      try n := n + d.Where(P).Single().Value;
      catch InvalidOperationException => n := n + 1; end try;
      try n := n + d.Where(P).First(Z).Value;
      catch InvalidOperationException => n := n + 1; end try;
      try n := n + d.Where(P).ElementAt(2).Value;
      catch IndexOutOfRangeException => n := n + 1; end try;
)BZL")), "2400\n");
}
