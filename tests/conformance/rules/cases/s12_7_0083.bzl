//! case: s12_7_0083
//! doc: spec
//! section: 12.7
//! title: a type test on a collection follows the variance of IEnumerable<T>
//! rule: It succeeds when the value's runtime type conforms to the interface (§14.2), or
//!   conforms to an instantiation of it that §12.9 converts to the target.
//! cites: 12.7, 12.9
//! expect: run
//! output: True
//!   True
//!   True
//!   False
//! issue: 10987
module Conf;

import System.Collections.Generic;

public class Animal
end Animal;

public class Dog: Animal
end Dog;

public class Program
  public static method Main()
    using var dogs := new Array<Dog>();
    var o: Object := dogs;
    Console.WriteLine(o is IEnumerable<Dog>);
    Console.WriteLine(o is IEnumerable<Animal>);
    Console.WriteLine(o is IReadOnlyList<Object>);
    Console.WriteLine(o is IList<Animal>);
  end Main;
end Program;
