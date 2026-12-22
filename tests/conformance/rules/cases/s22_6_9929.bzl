//! case: s22_6_9929
//! doc: spec
//! section: 22.6
//! title: a literal exact at one candidate and a later array exact at the other make the call ambiguous
//! rule: each of two candidates is exact on a
//! cites: 22.6, 15.4
//! expect: reject
//! diagnostic: ambiguous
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
  public method F(xs: Array<int>, ys: IEnumerable<Animal>)
    Console.WriteLine("first");
  end F;
  public method F(xs: Array<double>, ys: Array<Dog>)
    Console.WriteLine("second");
  end F;
end C;
public class Program
  public static method Main(): int
    using var c := new C();
    var ds: Array<Dog> := [];
    c.F([5], ds);
    return 0;
  end Main;
end Program;
