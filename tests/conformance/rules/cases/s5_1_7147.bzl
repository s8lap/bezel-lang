//! case: s5_1_7147
//! doc: spec
//! section: 5.1
//! title: an Array<int> argument converts to an IEnumerable<int> parameter at a method call
//! rule: public class Array<T>: IList<T>
//!   ... a type to an interface it implements or conforms to: classes by declaration or
//!   inheritance … A reference conversion of a reference-typed value is
//!   representation-preserving — the same reference viewed at a wider static type
//! cites: 5.1, 4.4, 22.5
//! expect: run
//! stdout: 6
//! issue: 11458
//! notes: Harvested from the #11458 review's corpus-candidates (inst.one).
//!   `Array<T>` implements `IList<T>` (stdlib §4.4), and that interface reaches
//!   `IEnumerable<T>` through `ICollection<T>` and `IReadOnlyCollection<T>`,
//!   so the argument converts to the interface the parameter declares, and the
//!   callee enumerates the caller's own elements: the conversion is
//!   representation-preserving, so the sum is the array's.
module Conf;
import System;
import System.Collections.Generic;

public class Program
  public static method Sum(xs: IEnumerable<int>): int
    var t := 0;
    for var x in xs do t := t + x; end for;
    return t;
  end Sum;
  public static method Main(): int
    using var a := new Array<int>(3);
    a.Add(1);
    a.Add(2);
    a.Add(3);
    Console.WriteLine(Sum(a));
    return 0;
  end Main;
end Program;
