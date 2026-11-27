//! case: s27_6_9765
//! doc: spec
//! section: 27.6
//! title: a bound method reference to a mutually recursive method that ends by storing this reads
//!   its own copy
//! rule: by reference for class- or interface-typed receivers, by copy for value-shaped receivers
//! cites: 27.6, 9.4, 28.9
//! expect: run
//! stdout: 1000
//! notes: Pins #9542 (fix 0042bfd84), reviewer probe q07. The reference captured a copy of the
//!   record, so the stored or returned value outlives the local it was formed from.
module Conf;

public class Holder
  public _n: N? := null;
  public _k: int := 0;
end Holder;

public record N(Name: string, Age: int)
  public method A(h: Holder, k: int): ()
    if k > 0 then
      B(h, k - 1);
    else
      h._n := this;
    end if;
  end A;

  public method B(h: Holder, k: int): ()
    A(h, k);
  end B;
end N;

public class Program
  public static method Main()
    var total := 0;
    for var i in 0 ..< 200 do
      using var h := new Holder();
      do
        var n := new N("p" + (i + 1000).ToString(), 30);
        var g: (Holder, int) -> () := n.A;
        g(h, 3);
      end;
      total := total + h._n!.Name.Length;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
