//! case: s7_5_7902
//! doc: spec
//! section: 7.5
//! title: a ?. call of an extension over a generic class returns the element type for string and double
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 26.5
//! expect: run
//! output: boxed
//!   2.5
module Conf;

import System;
import System.Collections.Generic;

public class Box<U>
  public v: U;
  public constructor(x: U)
    this.v := x;
  end constructor;
end Box;

extension Box<W>
  public method Get(): W
    return this.v;
  end Get;
end extension;

public class Program
  public static method Main(): int
    var b: Box<string>? := new Box<string>("boxed");
    var r := b?.Get();
    Console.WriteLine(r ?? "null");
    var c: Box<double>? := new Box<double>(2.5);
    var d := c?.Get();
    Console.WriteLine((d ?? -1.0).ToString());
    return 0;
  end Main;
end Program;
