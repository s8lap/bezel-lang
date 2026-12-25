//! case: s5_1_7150
//! doc: spec
//! section: 5.1
//! title: an Array<int> argument converts to an IEnumerable<int> parameter at an interface call
//! rule: public class Array<T>: IList<T>
//!   ... a type to an interface it implements or conforms to: classes by declaration or
//!   inheritance … A reference conversion of a reference-typed value is
//!   representation-preserving — the same reference viewed at a wider static type
//! cites: 5.1, 4.4, 11.2
//! expect: run
//! stdout: 6
//! issue: 11436
//! notes: Harvested from the #11458/#11436 review's corpus-candidates (the
//!   interface-typed parameter sets). The parameter's declared type is the
//!   interface, so the callee receives the array as an `IEnumerable<int>`
//!   view; the reference conversion is representation-preserving, so the
//!   interface dispatch reads the caller's own elements.
module Conf;
import System;
import System.Collections.Generic;

public interface ISum
  method Sum(xs: IEnumerable<int>): int;
end ISum;

public class S: ISum
  public method Sum(xs: IEnumerable<int>): int
    var t := 0;
    for var x in xs do t := t + x; end for;
    return t;
  end Sum;
end S;

public class Program
  public static method Main(): int
    using var a := new Array<int>(3);
    a.Add(1);
    a.Add(2);
    a.Add(3);
    var s: ISum := new S();
    Console.WriteLine(s.Sum(a));
    return 0;
  end Main;
end Program;
