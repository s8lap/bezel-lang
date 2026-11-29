//! case: s7_5_9204
//! doc: spec
//! section: 7.5
//! title: a ?. call whose argument is an owned-returning call result never calls it on a null receiver
//! rule: the argument and index expressions of the skipped suffixes are not evaluated either
//! cites: 7.5, 28.3.11, 7.7
//! expect: run
//! output: 50050
//!   live=0 made=50
//! notes: Harvested from the #9880 review (r43-rev-c289-9880, probe loop_owned_call), loop trimmed
//!   to 100 rounds with the made/destroyed counters kept.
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
  public static method Make(): owned Item return new Item(); end Make;
  public static method Stat()
    Console.WriteLine("live=" + Item.live.ToString() + " made=" + Item.made.ToString());
  end Stat;
  public static method Main()
    var n := 0;
    var a: Holder? := new Holder();
    var r: Holder? := null;
    for var i in 0..<100 do
      if i mod 2 = 0 then r := a; else r := null; end if;
      n := n + (r?.G(Make()) ?? 1000);
    end for;
    Console.WriteLine(n);
    Stat();
  end Main;
end Program;
