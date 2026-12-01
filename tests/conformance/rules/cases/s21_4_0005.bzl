//! case: s21_4_0005
//! doc: spec
//! section: 21.4
//! title: a string annotation over a SortedDictionary loop is rejected
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1
//! expect: reject
//! diagnostic: implicitly convertible
//! notes: Harvested from the #9933 review (rev-c05-9934, probe reject_a06_sorted_str). The element of a
//!   SortedDictionary<K, V> loop is a DictionaryEntry<K, V> record (stdlib 4.8 / 4.12), and 5.1 lists no
//!   conversion from a record to string, so the annotation is neither the element type nor implicitly
//!   convertible from it. The twin that annotates the loop with the exact DictionaryEntry type is s21_4_9917.
module Conf;

public class Program
  public static method Main()
    var d := new SortedDictionary<string, int>();
    d["a"] := 1;
    for var e: string in d do
      Console.WriteLine(e);
    end for;
  end Main;
end Program;
