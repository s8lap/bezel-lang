//! case: l4_19_0010
//! doc: stdlib
//! section: 4.19
//! title: the FrozenArray<T> element diagnostic names the type argument of a direct use
//! rule: In the message, `T` stands for the type argument at the instantiation
//! cites: 4.19
//! expect: reject
//! diagnostic: Dog is not eligible
//! issue: 10922
module Conf;

import System.Collections.Generic;

public class Dog
end Dog;

public class Program
  public static method Main()
    using var dogs := new Array<Dog>();
    using var frozen := FrozenArray<Dog>.From(dogs);
  end Main;
end Program;
