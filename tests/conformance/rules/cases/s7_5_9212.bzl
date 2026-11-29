//! case: s7_5_9212
//! doc: spec
//! section: 7.5
//! title: a ?. call on a null receiver never evaluates the key expressions of a Dictionary literal argument
//! rule: the argument and index expressions of the skipped suffixes are not evaluated either
//! cites: 7.5, 15.4
//! expect: run
//! output: 50100
//!   bumps=50
//! notes: Harvested from the #9880 review (r43-rev-c289-9880, probe lit_dict_nn1). The probe's
//!   literal had no observable element, so it was leak-only; an element expression `Ctr.Bump()`
//!   with a counter makes the skipped-argument rule observable on stdout.
module Conf;
public class Ctr
  public static bumps: int := 0;
  public static method Bump(): int
    Ctr.bumps := Ctr.bumps + 1;
    return 1;
  end Bump;
end Ctr;
public class Holder
  public constructor() end constructor;
  public method SumD(xs: Dictionary<int, int>): int return xs.Count; end SumD;
end Holder;
public class Program
  public static method Stat()
    Console.WriteLine("bumps=" + Ctr.bumps.ToString());
  end Stat;
  public static method Main()
    var n := 0;
    var a: Holder? := new Holder();
    var r: Holder? := null;
    for var i in 0..<100 do
      if i mod 2 = 1 then r := a; else r := null; end if;
      n := n + (r?.SumD([Ctr.Bump(): 2, 3: 4]) ?? 1000);
    end for;
    Console.WriteLine(n);
    Stat();
  end Main;
end Program;
