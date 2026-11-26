// Regression rows for narrow #9463 over a STRING-keyed receiver: a direct
// `Sum(selector)` / `Max(selector)` over a `Dictionary<string, V>` or a
// `Counter<string>` whose selector reads the entry's `Key`.
//
// DOCUMENTS (v0.360): stdlib §5 (the `IEnumerable<T>` operators `Sum` and
// `Max` with a selector), stdlib §4.8 (`Dictionary<K, V>` is an
// `IEnumerable<DictionaryEntry<K, V>>`; `DictionaryEntry` carries `Key` and
// `Value`), stdlib §4.20 (`Counter<K>` is an
// `IEnumerable<DictionaryEntry<K, int>>`); spec §28.9 / §28.11 (the snapshot
// the terminal folds over must keep its runtime-managed `string` Keys alive
// until the fold ends).
//
// THE DEFECT (review r43-rev-c96-f4-impl, finding F1). The terminal drains
// the dictionary's entry source into an `Array<DictionaryEntry<string, V>>`
// snapshot with `bz_lazy_to_array`. That drain disposes the pipeline before
// it returns, and the dispose releases every rebuilt Key
// (`bz_lazy_release_str_dict_keys`). The selector then read `e.Key` out of
// freed strings: a heap-use-after-free under ASan.
//
// THE ORACLE. Each row runs the review's probe shape (p22, p24 and p26) 200
// times under `runAotChecked` (generated-code ASan/LSan), so a use-after-free
// or a leaked Key fails the row. Each row also asserts the stdout the spec
// decides. Every expected value is the stdlib §5 fold over the entries the
// program inserted: Keys "abc" (3) and "de" (2), so Sum is 5 and Max is 3 per
// iteration.

#include <string>

#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

void expectOutChecked(const std::string& src, const std::string& want) {
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, want);
}

}  // namespace

// stdlib §5 Sum(selector) over stdlib §4.20 `Counter<string>` (review probe
// p26): 200 x (3 + 2) = 1000.
BEZEL_TEST(dict_counter_sum_max_str_key_9463,
           stdlib_5_sum_selector_reads_key_over_counter_string_9463) {
    expectOutChecked(R"(module Conf;
public class Program
  public static method Main()
    var total := 0;
    for var i in 0..<200 do
      using var t := new Counter<string>();
      t.Increment("abc");
      t.Increment("de");
      t.Increment("abc");
      total += t.Sum(lambda(e) => e.Key.Length);
    end;
    Console.WriteLine(total);
  end Main;
end Program;
)", "1000\n");
}

// stdlib §5 Max(selector) over stdlib §4.20 `Counter<string>`:
// 200 x max(3, 2) = 600.
BEZEL_TEST(dict_counter_sum_max_str_key_9463,
           stdlib_5_max_selector_reads_key_over_counter_string_9463) {
    expectOutChecked(R"(module Conf;
public class Program
  public static method Main()
    var total := 0;
    for var i in 0..<200 do
      using var t := new Counter<string>();
      t.Increment("de");
      t.Increment("abc");
      total += t.Max(lambda(e) => e.Key.Length);
    end;
    Console.WriteLine(total);
  end Main;
end Program;
)", "600\n");
}

// stdlib §5 Sum(selector) over stdlib §4.8 `Dictionary<string, int>` (review
// probe p24): 200 x (3 + 2) = 1000.
BEZEL_TEST(dict_counter_sum_max_str_key_9463,
           stdlib_5_sum_selector_reads_key_over_dictionary_string_int_9463) {
    expectOutChecked(R"(module Conf;
public class Program
  public static method Main()
    var total := 0;
    for var i in 0..<200 do
      using var d := new Dictionary<string, int>();
      d.Add("abc", 1);
      d.Add("de", 2);
      total += d.Sum(lambda(e) => e.Key.Length);
    end;
    Console.WriteLine(total);
  end Main;
end Program;
)", "1000\n");
}

// stdlib §5 Max(selector) over stdlib §4.8 `Dictionary<string, int>` (review
// probe p24): 200 x max(3, 2) = 600.
BEZEL_TEST(dict_counter_sum_max_str_key_9463,
           stdlib_5_max_selector_reads_key_over_dictionary_string_int_9463) {
    expectOutChecked(R"(module Conf;
public class Program
  public static method Main()
    var total := 0;
    for var i in 0..<200 do
      using var d := new Dictionary<string, int>();
      d.Add("abc", 1);
      d.Add("de", 2);
      total += d.Max(lambda(e) => e.Key.Length);
    end;
    Console.WriteLine(total);
  end Main;
end Program;
)", "600\n");
}

// stdlib §5 / §4.8: Sum and Max over a `Dictionary<string, Widget>` with a class
// Value (review probe p22): the Key selector folds after the Value selector,
// in the same iteration. Per iteration: Sum of Value.Size = 3 + 9 = 12, and
// Max of Key.Length = max(1, 2) = 2. Over 200 iterations: 2400 and 400.
BEZEL_TEST(dict_counter_sum_max_str_key_9463,
           stdlib_5_sum_and_max_selector_read_key_over_dictionary_string_class_9463) {
    expectOutChecked(R"(module Conf;
public sealed class Widget
  public Size: int := 2;
  public constructor(s: int)
    Size := s;
  end constructor;
end Widget;
public class Program
  public static method Main()
    var sizes := 0;
    var keys := 0;
    for var i in 0..<200 do
      using var w1 := new Widget(3);
      using var w2 := new Widget(9);
      using var d := new Dictionary<string, Widget>();
      d.Add("a", w1);
      d.Add("bc", w2);
      sizes += d.Sum(lambda(e) => e.Value.Size);
      keys += d.Max(lambda(e) => e.Key.Length);
    end;
    Console.WriteLine(sizes);
    Console.WriteLine(keys);
  end Main;
end Program;
)", "2400\n400\n");
}
