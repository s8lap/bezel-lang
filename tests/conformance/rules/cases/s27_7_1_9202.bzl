//! case: s27_7_1_9202
//! doc: spec
//! section: 27.7.1
//! title: a type-qualified property reference through a generic derived name equals the base's and is callable
//! rule: property references follow the method-reference rule (the getter is the method)
//! cites: 27.7.1, 27.6
//! expect: run
//! output: same
//!   4
//! notes: Harvested from the #9885 review (r43-rev-c300-9884, probe eq_gderived). Legs is declared once on the
//!   non-generic Animal and inherited by GD<int>; GD<int>.Legs and Animal.Legs denote that one getter, no
//!   receiver captured: equal. Calling the GD<string> reference on a GD<string> reads the virtual getter
//!   (4).
module Conf;

public class Animal
  public virtual property Legs: int => 4;
end Animal;

public class GD<T>: Animal
end GD;

public class Program
  public static method Main()
    var a: (GD<int>) -> int := GD<int>.Legs;
    var b: (GD<int>) -> int := Animal.Legs;
    var c: (GD<string>) -> int := GD<string>.Legs;
    if a = b then Console.WriteLine("same"); else Console.WriteLine("differ"); end if;
    Console.WriteLine(c(new GD<string>()));
  end Main;
end Program;
