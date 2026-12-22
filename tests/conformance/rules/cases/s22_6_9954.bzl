//! case: s22_6_9954
//! doc: spec
//! section: 22.6
//! title: an owning array of the element class beats one of its base class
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
  public method F(owned xs: OwningArray<Animal>)
    Console.WriteLine("animal");
  end F;
  public method F(owned xs: OwningArray<Dog>)
    Console.WriteLine("dog");
  end F;
end C;
public class Program
  public static method Main(): int
    using var c := new C();
    c.F([new Dog()]);
    return 0;
  end Main;
end Program;
