//! case: s5_1_7149
//! doc: spec
//! section: 5.1
//! title: an Array<int> argument converts to an IEnumerable<int> parameter at an imported call
//! rule: public class Array<T>: IList<T>
//!   ... a type to an interface it implements or conforms to: classes by declaration or
//!   inheritance … A reference conversion of a reference-typed value is
//!   representation-preserving — the same reference viewed at a wider static type
//!   ... Type-check every well-formed use of the module's public surface … with full
//!   signatures
//! cites: 5.1, 4.4, 2.8.2
//! expect: run
//! stdout: 6
//! issue: 11458
//! notes: Harvested from the #11458 review's corpus-candidates (the two-module
//!   sets). The callee is imported: §2.8.2 carries the parameter's type
//!   across the artifact boundary, so the same conversion is made there and
//!   the imported callee enumerates the caller's elements.
module Conf;
import System;
import System.Collections.Generic;
import Lib;

public class Program
  public static method Main(): int
    using var a := new Array<int>(3);
    a.Add(1);
    a.Add(2);
    a.Add(3);
    Console.WriteLine(H.Sum(a));
    return 0;
  end Main;
end Program;
