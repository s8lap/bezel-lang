//! case: s27_6_9761
//! doc: spec
//! section: 27.6
//! title: a bound method reference that passes this to a storing callee runs over its own copy
//! rule: by reference for class- or interface-typed receivers, by copy for value-shaped receivers
//! cites: 27.6, 9.4, 28.9
//! expect: run
//! stdout: 1000
//! notes: Pins #9542 (fix 0042bfd84), reviewer probe q03. The reference captured a copy of the
//!   record, so the stored or returned value outlives the local it was formed from.
module Conf;

public class Holder
  public _n: N? := null;
  public _k: int := 0;
end Holder;

public class Store
  public static method Put(h: Holder, x: N)
    h._n := x;
  end Put;

  public static method PutI(h: Holder, x: N): int
    h._n := x;
    return 1;
  end PutI;
end Store;

public record N(Name: string, Age: int)
  public method Reg(h: Holder): ()
    Store.Put(h, this);
  end Reg;
end N;

public class Program
  public static method Main()
    var total := 0;
    for var i in 0 ..< 200 do
      using var h := new Holder();
      do
        var n := new N("p" + (i + 1000).ToString(), 30);
        var g: (Holder) -> () := n.Reg;
        g(h);
      end;
      total := total + h._n!.Name.Length;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
