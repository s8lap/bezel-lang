//! case: l4_8_9981
//! doc: stdlib
//! section: 4.8
//! title: Add(entry) of a narrowed nullable dictionary entry copies Key and Value
//! rule: `Add(entry)` is `Add(entry.Key, entry.Value)`
//! cites: 4.8, 7.2
//! expect: run
//! output: 1
//!   10
//! issue: 10082
//! notes: Harvested by R44 h09 from the c31a review probe; verdict traced from the cited sentence.
module Conf;
// trace: d holds {1: 10}. ElementAtOrNull(0) yields the entry as DictionaryEntry<int, int>?; inside `if e <> null` it is narrowed (7.2) to the non-nullable entry, so d2.Add(e) is d2.Add(e.Key, e.Value) = Add(1, 10). d2.Count = 1; d2[1] = 10.

public class C
  public static method Main(): int
    using var d := new Dictionary<int, int>();
    d[1] := 10;
    using var d2 := new Dictionary<int, int>();
    var e := d.ElementAtOrNull(0);
    if e <> null then d2.Add(e); end if;
    Console.WriteLine(d2.Count);
    Console.WriteLine(d2[1]);
    return 0;
  end Main;
end C;
