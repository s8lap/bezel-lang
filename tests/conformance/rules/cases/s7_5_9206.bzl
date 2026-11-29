//! case: s7_5_9206
//! doc: spec
//! section: 7.5
//! title: a ?. call whose argument is a new generic class instance never constructs it on a null receiver
//! rule: the argument and index expressions of the skipped suffixes are not evaluated either
//! cites: 7.5, 28.3.11, 7.7
//! expect: run
//! output: 50050
//!   made=50 freed=50
//! notes: Harvested from the #9880 review (r43-rev-c289-9880, probe loop_generic_new), loop trimmed
//!   to 100 rounds with the made/destroyed counters kept.
module Conf;
public class Item
  public static live: int := 0;
  public static made: int := 0;
  public constructor() Item.live := Item.live + 1; Item.made := Item.made + 1; end constructor;
  destructor Item.live := Item.live - 1; end destructor;
end Item;
public class Ctr
  public static made: int := 0;
  public static freed: int := 0;
end Ctr;
public class Box<T>
  public constructor() Ctr.made := Ctr.made + 1; end constructor;
  public method Hi(): int => 1;
  destructor Ctr.freed := Ctr.freed + 1; end destructor;
end Box;
public class Holder
  public constructor() end constructor;
  public method B(b: Box<Item>): int => b.Hi();
end Holder;
public class Program
  public static method Stat()
    Console.WriteLine("made=" + Ctr.made.ToString() + " freed=" + Ctr.freed.ToString());
  end Stat;
  public static method Main()
    var n := 0;
    var a: Holder? := new Holder();
    var r: Holder? := null;
    for var i in 0..<100 do
      if i mod 2 = 0 then r := a; else r := null; end if;
      n := n + (r?.B(new Box<Item>()) ?? 1000);
    end for;
    Console.WriteLine(n);
    Stat();
  end Main;
end Program;
