//! case: s39_1_7984
//! doc: spec
//! section: 39.1
//! title: a function value that captures a local may not be given a field by `ref`
//! rule: A violation is rejected at the call site
//! cites: 39.1
//! expect: reject
//! diagnostic: outlive
//! issue: 11649
module Conf;

public class Item
  public N: int;

  public constructor(n: int)
    N := n;
  end constructor;

  destructor
    Console.WriteLine($"disposed {N}");
  end destructor;
end Item;

public class Reg
  private _it: Item? := null;

  public method Go()
    using var x := new Item(1);
    var set := lambda(ref r: Item?) => do r := x; end;
    set(ref _it);
  end Go;
end Reg;

public class Program
  public static method Main()
    using var r := new Reg();
    r.Go();
  end Main;
end Program;
