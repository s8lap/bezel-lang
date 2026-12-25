//! case: s5_1_7154
//! doc: spec
//! section: 5.1
//! title: a string argument converts to an IEnumerable<char> parameter
//! rule: public class String: IEnumerable<char>
//!   ... a type to an interface it implements or conforms to: classes by declaration or
//!   inheritance … A reference conversion of a reference-typed value is
//!   representation-preserving — the same reference viewed at a wider static type
//! cites: 5.1, 9.6
//! expect: run
//! stdout: 6
//! issue: 11458
//! notes: Harvested from the #11458 review's corpus-candidates (str.meth).
//!   The string type declares the enumeration interface over its own
//!   element type, `char`, so the string converts to `IEnumerable<char>` the
//!   same way any conforming class converts to an interface it implements,
//!   and the callee enumerates the string's own characters. The corpus's own
//!   search for this rule ("a type to an interface it implements or conforms
//!   to") found 37 rows; the one that also converts a string is s14_2_6673,
//!   at a VARIABLE DECLARATION (`var e: IEnumerable<char> := "abc";`) rather
//!   than at an argument, and the rows s5_1_7147 to s5_1_7153 are the same
//!   conversion as this one, at seven kinds of call.
module Conf;
import System;
import System.Collections.Generic;

public class Program
  public static method Count(xs: IEnumerable<char>): int
    var t := 0;
    for var x in xs do t := t + 1; end for;
    return t;
  end Count;
  public static method Main(): int
    var a := "abcdef";
    Console.WriteLine(Count(a));
    return 0;
  end Main;
end Program;
