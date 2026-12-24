//! case: l4_19_0011
//! doc: stdlib
//! section: 4.19
//! title: the FrozenArray<T> element diagnostic names the argument that a generic method receives
//! rule: In the message, `T` stands for the type argument at the instantiation
//! cites: 4.19, spec 3.6
//! expect: reject
//! diagnostic: Dog is not eligible
//! issue: 10922
module Conf;

import System.Collections.Generic;

public class Dog
end Dog;

public class Freezer
  public static method Length<T>(a: Array<T>): int
    using var z := FrozenArray<T>.From(a);
    return z.Length;
  end Length;
end Freezer;

public class Program
  public static method Main()
    using var dogs := new Array<Dog>();
    Console.WriteLine(Freezer.Length(dogs));
  end Main;
end Program;
