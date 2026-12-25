//! case: s12_9_6601
//! doc: spec
//! section: 12.9
//! title: a covariant interface converts at the variance-induced conversion
//! rule: under `out`, `I<S>` converts to `I<T>` when `S` so converts
//!   to `T`
//! cites: 12.9, 5.1, 4.4
//! expect: run
//! stdout: ok
module Conf;
// trace: IEnumerable<out T> is covariant and Dog so converts to Animal, so IEnumerable<Dog> converts to IEnumerable<Animal>; the assignment is admitted and the program prints ok.
import System.Collections.Generic;

public class Animal
end Animal;

public class Dog: Animal
end Dog;

public class Program
  public static method Main()
    var a: Array<Dog> := [new Dog()];
    var e: IEnumerable<Animal> := a;
    Console.WriteLine("ok");
  end Main;
end Program;
