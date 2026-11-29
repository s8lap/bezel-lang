//! case: s7_5_9207
//! doc: spec
//! section: 7.5
//! title: inside an iterator body a ?. call on a null receiver never evaluates its owned-temporary argument
//! rule: the argument and index expressions of the skipped suffixes are not evaluated either
//! cites: 7.5, 28.3.11, 7.7
//! expect: run
//! output: 50050
//!   live=0 made=50
//! notes: Harvested from the #9880 review (r43-rev-c289-9880, probe ia_item_nn1), loop trimmed to
//!   100 rounds with the made/destroyed counters kept.
module Conf;
public class Item
  public static live: int := 0;
  public static made: int := 0;
  public constructor() Item.live := Item.live + 1; Item.made := Item.made + 1; end constructor;
  destructor Item.live := Item.live - 1; end destructor;
end Item;
public class Holder
  public constructor() end constructor;
  public method G(x: Item): int => 1;
end Holder;
public class Program
  public static method Stat()
    Console.WriteLine("live=" + Item.live.ToString() + " made=" + Item.made.ToString());
  end Stat;
  public static method Gen(h: Holder?, a: Holder?): IEnumerable<int>
    for var i in 0..<100 do
      var r: Holder? := null;
      if i mod 2 = 1 then r := a; else r := h; end if;
      yield return (r?.G(new Item()) ?? 1000);
    end for;
  end Gen;
  public static method Main()
    var h: Holder? := null;
    var a: Holder? := new Holder();
    var n := 0;
    for var x in Gen(h, a) do n := n + x; end for;
    Console.WriteLine(n);
    Stat();
  end Main;
end Program;
