//! case: s27_6_9767
//! doc: spec
//! section: 27.6
//! title: a bound method reference over a record parameter whose method stores this reads its own
//!   copy
//! rule: by reference for class- or interface-typed receivers, by copy for value-shaped receivers
//! cites: 27.6, 9.4, 28.9
//! expect: run
//! stdout: 1000
//! notes: Pins #9542 (fix 0042bfd84), reviewer probe q10. The reference captured a copy of the
//!   record, so the stored or returned value outlives the local it was formed from.
module Conf;

public class Holder
  public _n: N? := null;
  public _k: int := 0;
end Holder;

public record N(Name: string, Age: int)
  public method Tag(h: Holder): string
    h._n := this;
    return Name;
  end Tag;
end N;

public class Helper
  public static method Outer(p: N, h: Holder): int
    var g: (Holder) -> string := p.Tag;
    return g(h).Length;
  end Outer;
end Helper;

public class Program
  public static method Main()
    var total := 0;
    for var i in 0 ..< 200 do
      using var h := new Holder();
      do
        var n := new N("p" + (i + 1000).ToString(), 30);
        h._k := Helper.Outer(n, h);
      end;
      total := total + h._n!.Name.Length + h._k - 5;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
