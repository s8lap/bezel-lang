//! case: s22_6_9951
//! doc: spec
//! section: 22.6
//! title: a literal exact at one candidate and a value exact at the other make the call ambiguous
//! rule: If no candidate is unambiguously better — because each of two candidates is exact on a
//!   different argument, or because the remaining candidates all rely on implicit conversions
//!   that this rule treats as equally ranked — the call is ambiguous and is a compile error.
//! cites: 12.9
//! expect: reject
//! diagnostic: ambiguous
//! issue: 10652
//! notes: The compiler runs the second candidate.
module Conf;
import System;
import System.Collections;
public class Animal
end Animal;
public class Dog: Animal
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
