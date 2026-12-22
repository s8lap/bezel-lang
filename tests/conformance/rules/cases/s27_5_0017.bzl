//! case: s27_5_0017
//! doc: spec
//! section: 27.5
//! title: a pin of a captured alias freezes a source assigned after the pin
//! rule: An alias or a `using var` pin initialized from the variable is such a read and takes the whole union, whatever the order of the assignments
//! cites: 27.5, 28.3, 28.10
//! expect: reject
//! diagnostic: cannot consume
//! issue: 7654
module Conf;

public class U
  public N: int;
  public constructor(n: int)
    this.N := n;
  end constructor;
end U;

public class Program
  static method Take(owned u: U)
  end Take;

  public static method Main()
    var a := new U(100);
    var b := new U(200);
    var p := a;
    var show := lambda() => Console.WriteLine(p.N);
    using var pin := p;
    p := b;
    Take(move b);
    Console.WriteLine(pin.N);
  end Main;
end Program;
