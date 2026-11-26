//! case: s12_9_9903
//! doc: spec
//! section: 12.9
//! title: Concat refuses an Array<Box<string>> argument on an Array<Box<int>> receiver
//! rule: Classes, records, and concrete generic types are always invariant
//! cites: 12.9, 5, 26.5
//! expect: reject
//! diagnostic: the argument to `Concat` has element type
//! notes: Harvested from the #9451 review (r43-rev-m176-9451, b07_generic_class_mism). T is Box<int> by the
//!   receiver; Box<string> is not a reference conversion to Box<int> (a concrete generic class is invariant
//!   in its arguments), so IEnumerable<Box<string>> does not convert to IEnumerable<Box<int>>. Accepting
//!   twin: s12_9_9904.
module Conf;

public class Box<T>
  public Value: T;

  public constructor(v: T)
    Value := v;
  end constructor;
end Box;

public class Program
  public static method Main()
    var a := new Array<Box<int>>();
    var b := new Array<Box<string>>();
    Console.WriteLine(a.Concat(b).Count());
  end Main;
end Program;
