//! case: l4_8_9982
//! doc: stdlib
//! section: 4.8
//! title: a non-nullable entry local and a for-in entry at Contains, in and Remove
//! rule: `Contains(entry)` is `true` iff the key is present **and** the stored value equals `entry.Value`
//! cites: 4.8, 17.5
//! expect: run
//! output: True
//!   True
//!   True
//!   True
//!   0
//! issue: 10082
//! notes: Harvested by R44 h09 from the c31b review probe; verdict traced from the cited sentence.
module Conf;
// trace: d = {1: 10}; e = d.ElementAt(0) = (1, 10). d.Contains(e): key present and value equal: True. `e in d` is d.Contains(e): True. The for-in entry x = (1, 10): True. d.Remove(e) removes only when both match: True. d.Count = 0. Output True x4 then 0.

public class C
  public static method Main(): int
    using var d := new Dictionary<int, int>();
    d[1] := 10;
    var e := d.ElementAt(0);
    Console.WriteLine(d.Contains(e));
    Console.WriteLine(e in d);
    for var x in d do Console.WriteLine(d.Contains(x)); end;
    Console.WriteLine(d.Remove(e));
    Console.WriteLine(d.Count);
    return 0;
  end Main;
end C;
