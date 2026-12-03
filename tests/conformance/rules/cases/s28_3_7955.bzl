//! case: s28_3_7955
//! doc: spec
//! section: 28.3
//! title: the same plain-parameter store through a concrete-typed receiver is admitted like the interface
//! rule: is admitted at the call, for a local, virtual, interface or imported callee alike
//! cites: 28.3, 28.11
//! expect: run
//! stdout: 0
module Conf;

public class Box
  public V: int;
  public constructor(v: int)
    this.V := v;
  end constructor;
end Box;

public interface IPut
  method Put(x: Box, l: Array<Object>): int;
end IPut;

public class Putter: IPut
  public constructor()
  end constructor;

  public method Put(x: Box, l: Array<Object>): int
    l.Add(x);
    return 0;
  end Put;
end Putter;

public class Program
  public static method Main(): int
    var acc := 0;
    var p := new Putter();
    var arr := new Array<Object>();
    for var i in 0..<3 do
      var b := new Box(i);
      acc := acc + p.Put(b, arr);
      arr.Clear();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
