//! case: l4_9_9945
//! doc: stdlib
//! section: 4.9
//! title: the Keys and Values views of an OwningDictionary keep Any, All, Aggregate and Concat
//! rule: The interface conformance is `IDisposable` only — not `IOwningCollection<DictionaryEntry<K, V>>`.
//! cites: 4.9, 5
//! expect: run
//! output: True True 3 4
//! notes: Harvested from the #9345 review (r43-rev-m155-9345, od_kept2). Twin of the l4_9_9940 family: the
//!   refusal is of the operators on the OwningDictionary itself (conformance IDisposable only); its Keys and
//!   Values are IReadOnlyCollection views (stdlib 4.9) and so keep every stdlib 5 operator. Trace: keys
//!   a, b are non-empty (Any True); both Values have V > 0 (All True); Values.Aggregate(0, +) is 1 + 2 = 3;
//!   Keys.Concat(Keys) has 4 elements. The program asserts values only, never a leak count.
module Conf;

public class Box
  public V: int := 1;
  public constructor(v: int)
    V := v;
  end constructor;
end Box;

public class Program
  public static method Main()
    using var od := new OwningDictionary<string, Box>();
    od["a"] := new Box(1);
    od["b"] := new Box(2);
    var a1 := od.Keys.Any();
    var a2 := od.Values.All(lambda(b) => b.V > 0);
    var a3 := od.Values.Aggregate(0, lambda(acc, b) => acc + b.V);
    var a5 := od.Keys.Concat(od.Keys).ToArray();
    Console.WriteLine($"{a1} {a2} {a3} {a5.Count}");
  end Main;
end Program;
