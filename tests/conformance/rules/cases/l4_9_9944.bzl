//! case: l4_9_9944
//! doc: stdlib
//! section: 4.9
//! title: Sum through the null-conditional spelling is not offered on an OwningDictionary
//! rule: The interface conformance is `IDisposable` only — not `IOwningCollection<DictionaryEntry<K, V>>`.
//! cites: 4.9, 5, 26.5
//! expect: reject
//! diagnostic: IDisposable
//! notes: Harvested from the #9345 review (r43-rev-m155-9345). OwningDictionary conforms to IDisposable only
//!   (stdlib 4.9), so no IEnumerable operator of stdlib 5 is an extension candidate on it (26.5 rule 2: blocks
//!   on the receiver's type, base types or implemented interfaces), and the compiler before the #9345 fix ADMITTED the `?.` spelling.
//!   Accepting twin: l4_9_9946
//!   (the same operator on a borrowing Array).
module Conf;

public class Box
  public V: int := 1;
end Box;

public class Program
  public static method Main()
    using var od := new OwningDictionary<string, Box>();
    od["a"] := new Box();
    var arr := new Array<Box>();
    var od2: OwningDictionary<string, Box>? := null;
    var v := od2?.Sum(lambda(x) => 1);
  end Main;
end Program;
