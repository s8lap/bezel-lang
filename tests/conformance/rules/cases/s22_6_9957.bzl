//! case: s22_6_9957
//! doc: spec
//! section: 22.6
//! title: a class element is exact at its own type and converting at an interface it lists
//! rule: The candidate is exact at the position when every element is exact at that type, and
//! cites: 22.6, 15.4
//! expect: run
//! output: dog
//! issue: 10652
module Conf;

import System;
import System.Collections.Generic;

public interface IShape
  method Area(): int;
end IShape;
public class Animal
end Animal;
public class Dog: Animal, IShape
  public method Area(): int => 1;
end Dog;
public class C
  public method F(xs: Array<IShape>)
    Console.WriteLine("shape");
  end F;
  public method F(xs: Array<Dog>)
    Console.WriteLine("dog");
  end F;
end C;
public class Program
  public static method Main(): int
    using var c := new C();
    using var d := new Dog();
    c.F([d]);
    return 0;
  end Main;
end Program;
