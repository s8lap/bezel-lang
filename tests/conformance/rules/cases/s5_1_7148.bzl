//! case: s5_1_7148
//! doc: spec
//! section: 5.1
//! title: an Array<int> argument converts to an IEnumerable<int> parameter at a constructor call
//! rule: public class Array<T>: IList<T>
//!   ... a type to an interface it implements or conforms to: classes by declaration or
//!   inheritance … A reference conversion of a reference-typed value is
//!   representation-preserving — the same reference viewed at a wider static type
//! cites: 5.1, 4.4, 17.7
//! expect: run
//! stdout: 6
//! issue: 11458
//! notes: Harvested from the #11458 review's corpus-candidates (inst.set).
//!   A `new` expression's argument list reaches the constructor's parameters
//!   through the same conversions as a call's (§17.7), so the array is
//!   converted to the interface view and the constructor enumerates the
//!   caller's elements.
module Conf;
import System;
import System.Collections.Generic;

public class Box
  public n: int := 0;
  public constructor(xs: IEnumerable<int>)
    for var x in xs do n := n + x; end for;
  end constructor;
end Box;

public class Program
  public static method Main(): int
    using var a := new Array<int>(3);
    a.Add(1);
    a.Add(2);
    a.Add(3);
    using var b := new Box(a);
    Console.WriteLine(b.n);
    return 0;
  end Main;
end Program;
