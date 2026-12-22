//! case: s22_6_9952
//! doc: spec
//! section: 22.6
//! title: an element type that no conversion reaches leaves one candidate applicable
//! rule: A candidate is applicable at the position when its parameter type, after substitution,
//!   is a target the literal can have: the literal's form fits (sequence or `key: value`), an
//!   inline array's length equals the element count, and every element expression is
//!   applicable at the target's element type, a key and a value each at its own.
//! expect: run
//! output: first
//! notes: Array<int> converts to IEnumerable<int> and not to Array<double>.
module Conf;
import System;
import System.Collections;
public class C
  public method F(xs: Array<IEnumerable<int>>)
    Console.WriteLine("first");
  end F;
  public method F(xs: Array<Array<double>>)
    Console.WriteLine("second");
  end F;
end C;
public class Program
  public static method Main(): int
    using var c := new C();
    var a: Array<int> := [1];
    c.F([a]);
    return 0;
  end Main;
end Program;
