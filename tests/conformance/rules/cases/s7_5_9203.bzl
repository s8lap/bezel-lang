//! case: s7_5_9203
//! doc: spec
//! section: 7.5
//! title: a ?. call on a null receiver evaluates neither a Wrap nor the Item inside its argument
//! rule: the argument and index expressions of the skipped suffixes are not evaluated either
//! cites: 7.5, 28.3.11, 7.7
//! expect: run
//! output: 50100
//!   live=0 made=50
//! notes: Harvested from the #9880 review (r43-rev-c289-9880, probe x_wrap), loop trimmed to 100
//!   rounds with the made/destroyed counters kept.
module Conf;
public class Item
  public static live: int := 0;
  public static made: int := 0;
  public constructor() Item.live := Item.live + 1; Item.made := Item.made + 1; end constructor;
  destructor Item.live := Item.live - 1; end destructor;
end Item;
public class Wrap
  private owned _it: Item;
  public constructor(owned it: Item) _it := it; end constructor;
end Wrap;
public class Holder
  public constructor() end constructor;
  public method W(w: Wrap): int => 2;
end Holder;
public class Program
  public static method Stat()
    Console.WriteLine("live=" + Item.live.ToString() + " made=" + Item.made.ToString());
  end Stat;
  public static method Main()
    var n := 0;
    var a: Holder? := new Holder();
    var r: Holder? := null;
    for var i in 0..<100 do
      if i mod 2 = 1 then r := a; else r := null; end if;
      n := n + (r?.W(new Wrap(new Item())) ?? 1000);
    end for;
    Console.WriteLine(n);
    Stat();
  end Main;
end Program;
