//! case: s12_9_9904
//! doc: spec
//! section: 12.9
//! title: Concat accepts an Array<Box<int>> argument on an Array<Box<int>> receiver
//! rule: Classes, records, and concrete generic types are always invariant
//! cites: 12.9, 5
//! expect: run
//! stdout: 2
//! notes: Accepting twin of s12_9_9903 (identical element types). Trace: one Box<int> on each side, so 2.
module Conf;

public class Box<T>
  public Value: T;

  public constructor(v: T)
    Value := v;
  end constructor;
end Box;

public class Program
  public static method Main()
    var x := new Box<int>(1);
    var y := new Box<int>(2);
    var a := new Array<Box<int>>();
    a.Add(x);
    var b := new Array<Box<int>>();
    b.Add(y);
    Console.WriteLine(a.Concat(b).Count());
  end Main;
end Program;
