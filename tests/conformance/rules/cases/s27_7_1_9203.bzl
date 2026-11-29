//! case: s27_7_1_9203
//! doc: spec
//! section: 27.7.1
//! title: two type-qualified references to one generic class's property at the same instantiation are equal
//! rule: property references follow the method-reference rule (the getter is the method)
//! cites: 27.7.1, 27.6
//! expect: run
//! output: same
//!   3
//!   5
//! notes: Harvested from the #9885 review (r43-rev-c300-9884, probe eq_generic; the cross-instantiation
//!   comparison is left out as unpinned). Both a and a2 denote Box<int>.Size and capture no receiver:
//!   equal. Trace: a(bi) reads Size = 3, s(bs) reads Size = 5.
module Conf;

public class Box<T>
  public property Size: int;
  public property Item: T;
  public constructor(n: int, it: T)
    Size := n;
    Item := it;
  end constructor;
end Box;

public class Program
  public static method Main()
    var a: (Box<int>) -> int := Box<int>.Size;
    var a2: (Box<int>) -> int := Box<int>.Size;
    var s: (Box<string>) -> int := Box<string>.Size;
    var bi := new Box<int>(3, 7);
    var bs := new Box<string>(5, "xy");
    if a = a2 then Console.WriteLine("same"); else Console.WriteLine("differ"); end if;
    Console.WriteLine(a(bi));
    Console.WriteLine(s(bs));
  end Main;
end Program;
