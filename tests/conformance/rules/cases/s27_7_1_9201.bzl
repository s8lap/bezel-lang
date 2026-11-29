//! case: s27_7_1_9201
//! doc: spec
//! section: 27.7.1
//! title: a type-qualified property reference through a derived name equals the declaring type's
//! rule: property references follow the method-reference rule (the getter is the method)
//! cites: 27.7.1, 27.6
//! expect: run
//! output: same
//!   different
//! notes: Harvested from the #9885 review (r43-rev-c300-9884, probe eq_gderived, non-generic form). Legs is
//!   declared only on Animal, so Bird.Legs and Animal.Legs denote the same getter and capture no
//!   receiver: equal. Animal.Tail is another getter: unequal (same method is required).
module Conf;

public class Animal
  public property Legs: int;
  public property Tail: int;
end Animal;

public class Bird: Animal
end Bird;

public class Program
  public static method Main()
    var a: (Bird) -> int := Bird.Legs;
    var b: (Bird) -> int := Animal.Legs;
    var c: (Bird) -> int := Animal.Tail;
    if a = b then Console.WriteLine("same"); else Console.WriteLine("differ"); end if;
    if a = c then Console.WriteLine("same"); else Console.WriteLine("different"); end if;
  end Main;
end Program;
