//! case: s5_1_7152
//! doc: spec
//! section: 5.1
//! title: an Array<int> argument converts to an IEnumerable<int> parameter at an extension call
//! rule: public class Array<T>: IList<T>
//!   ... a type to an interface it implements or conforms to: classes by declaration or
//!   inheritance … A reference conversion of a reference-typed value is
//!   representation-preserving — the same reference viewed at a wider static type
//! cites: 5.1, 4.4, 26.5
//! expect: run
//! stdout: 6
//! issue: 11458
//! notes: Harvested from the #11458 review's corpus-candidates (extern.ext).
//!   An extension block's method is called with the receiver first and its
//!   own arguments after, and the argument reaches the parameter through the
//!   same conversions as any other call's, so the array is converted to the
//!   interface view there too.
module Conf;
import System;
import System.Collections.Generic;

public class Box
  public n: int := 0;
end Box;

extension Box
  public method Take(xs: IEnumerable<int>): int
    var t := 0;
    for var x in xs do t := t + x; end for;
    return t;
  end Take;
end;

public class Program
  public static method Main(): int
    using var a := new Array<int>(3);
    a.Add(1);
    a.Add(2);
    a.Add(3);
    using var b := new Box();
    Console.WriteLine(b.Take(a));
    return 0;
  end Main;
end Program;
