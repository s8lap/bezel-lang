//! case: s27_1_1_9904
//! doc: spec
//! section: 27.1.1
//! title: an if expression joining (Dog) -> () with (Cat) -> () has no common type
//! rule: the target's parameter type must reach the value's by a reference conversion
//! cites: 20, 5.1
//! expect: reject
//! diagnostic: no common type
//! notes: Harvested from the #9474 review (r43-rev-m191-9474, probe sibling_params). Section 20: the two
//!   branches must have a common type, and an arm converts into the other only if section 27.1.1 allows
//!   the function-typed value there.
module Conf;

import System;

public class Animal
end Animal;

public class Dog: Animal
end Dog;

public class Cat: Animal
end Cat;

public class Program
  public static method Main(): int
    var a: (Dog) -> () := lambda(d: Dog) => Console.WriteLine("dog");
    var b: (Cat) -> () := lambda(c: Cat) => Console.WriteLine("cat");
    var k := 1;
    var c := (if k = 0 then a else b);
    return 0;
  end Main;
end Program;
