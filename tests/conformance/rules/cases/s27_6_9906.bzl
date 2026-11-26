//! case: s27_6_9906
//! doc: spec
//! section: 27.6
//! title: an extension-method reference over a narrowed nullable int receiver
//!   captures the int by copy
//! rule: the instance is captured at formation — by reference for class- or
//!   interface-typed receivers, by copy for value-shaped receivers
//! cites: 27.6, 7.4
//! expect: run
//! output: 42
//!   -1
//! notes: Harvested from the #9483 review (r43-rev-m196-9483, probe
//!   a6_prim_nullable). Trace: Mk(21) narrows o to int 21, o.Dbl copies it, Dbl
//!   returns 21 * 2 = 42; Mk(null) takes the lambda, -1.
module Conf;

import System;

public extension int
  public method Dbl(): int => this * 2;
end;

public class Program
  private static method Mk(o: int?): () -> int
    if o <> null then
      var f: () -> int := o.Dbl;
      return f;
    end;
    return lambda() => -1;
  end Mk;

  public static method Main()
    Console.WriteLine(Mk(21)());
    Console.WriteLine(Mk(null)());
  end Main;
end Program;
