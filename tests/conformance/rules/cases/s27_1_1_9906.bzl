//! case: s27_1_1_9906
//! doc: spec
//! section: 27.1.1
//! title: an if expression joining (Animal) -> () with (Dog) -> () takes (Dog) -> () and runs the selection
//! rule: Parameter slots** of class or interface type, nullable or not, are **contravariant
//! cites: 20, 5.1
//! expect: run
//! stdout: animal
//! notes: Harvested from the #9474 review (r43-rev-m191-9474, probe contra_params). Admitting twin of the
//!   function-type join rejects.
module Conf;

import System;

public class Animal
end Animal;

public class Dog: Animal
end Dog;

public class Program
  public static method Main(): int
    var fa: (Animal) -> () := lambda(a: Animal) => Console.WriteLine("animal");
    var fd: (Dog) -> () := lambda(d: Dog) => Console.WriteLine("dog");
    var k := 0;
    var c := (if k = 0 then fa else fd);
    c(new Dog());
    return 0;
  end Main;
end Program;
