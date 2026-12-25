//! case: s5_1_7151
//! doc: spec
//! section: 5.1
//! title: an Array<int> argument converts to an IEnumerable<int> parameter at a base call
//! rule: public class Array<T>: IList<T>
//!   ... a type to an interface it implements or conforms to: classes by declaration or
//!   inheritance … A reference conversion of a reference-typed value is
//!   representation-preserving — the same reference viewed at a wider static type
//! cites: 5.1, 4.4, 12.8
//! expect: run
//! stdout: 6
//! issue: 11458
//! notes: Harvested from the #11458 review's corpus-candidates (the base-call
//!   shape). The base call in the inheritance clause binds the base
//!   constructor's parameters like any other call site's, so the array is
//!   converted to the interface view before the base constructor runs.
module Conf;
import System;
import System.Collections.Generic;

public class B
  public n: int := 0;
  public constructor(xs: IEnumerable<int>)
    for var x in xs do n := n + x; end for;
  end constructor;
end B;

public class D: B
  public constructor(xs: IEnumerable<int>)
    base(xs);
  end constructor;
end D;

public class Program
  public static method Main(): int
    using var a := new Array<int>(3);
    a.Add(1);
    a.Add(2);
    a.Add(3);
    using var d := new D(a);
    Console.WriteLine(d.n);
    return 0;
  end Main;
end Program;
