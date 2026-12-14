//! case: l4_8_9903
//! doc: stdlib
//! section: 4.8
//! title: the three element readers of a Dictionary<int, int> agree on one element type
//! rule: Iteration over a `Dictionary<K, V>` — `for var entry in dict do ... end` — yields `DictionaryEntry<K, V>` values (the element type of the `ICollection<DictionaryEntry<K, V>>` conformance), one per live entry in a single pass, in insertion order.
//! cites: 4.8, 4.1, 4.12, 26.5
//! expect: run
//! output: 1 2
//!   True
//!   ok
//! issue: 10721
//! notes: Harvested from the r46-rev-ff-10708 review (probe three_readers). The map's ELEMENT TYPE is read at three sites in the
//!   compiler, and this program exercises all three in one program so they are seen to agree: the `for`-in element inference, the
//!   entry-shaped member check, and the §26.5 built-in-interface table (the table the #10721 use-after-free published from).
//!   Trace: stdlib §4.8 declares `public class Dictionary<K, V>: ICollection<DictionaryEntry<K, V>>`, so the map's element type is the
//!   CONSTRUCTED DictionaryEntry<int, int> — and §4.8 states that iteration "yields `DictionaryEntry<K, V>` values (the element type
//!   of the `ICollection<DictionaryEntry<K, V>>` conformance), one per live entry in a single pass, in insertion order", with
//!   `entry.Key` and `entry.Value` reading the entry. So the `for`-in loop over the map yields ONE entry, whose Key is 1 and whose
//!   Value is 2 — the first line of output is "1 2". `Contains(key)` is §4.8's alias of ContainsKey, so Contains(1) on a map holding
//!   the key 1 is true, and §8.5's worked rendering gives the second line "True". The third reader — the generic-method call at the
//!   §26.5 table — is admitted and the program prints "ok".
//!   MEASURED: on the rejected ancestor 88e71f247 this program SEGFAULTS the compiler (rc=139); on the fix-forward 9c2117aed it
//!   compiles, runs, and prints "1 2", "True", "ok". The row is RED on the ancestor BY CRASHING and GREEN on the fix.
module Conf;

public class Helpers
  public static method Take<T>(xs: IEnumerable<T>): int
    return 0;
  end Take;
end Helpers;

public class Program
  public static method Main(): int
    var d := new Dictionary<int, int>();
    d.Add(1, 2);
    // reader 1: the `for`-in element inference (sema/ForElem.hpp)
    for var e in d do
      Console.WriteLine($"{e.Key} {e.Value}");
    end for;
    // reader 2: the entry-shaped member check (sema/DictionaryElem.hpp)
    Console.WriteLine($"{d.Contains(1)}");
    // reader 3: the §26.5 builtin-interface table (sema/BuiltinInterfaceAncestors.hpp)
    var n := Helpers.Take(d);
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
