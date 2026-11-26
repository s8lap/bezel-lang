//! case: s27_6_9905
//! doc: spec
//! section: 27.6
//! title: a method reference over a narrowed nullable enum receiver captures
//!   the enum value by copy
//! rule: the instance is captured at formation — by reference for class- or
//!   interface-typed receivers, by copy for value-shaped receivers
//! cites: 27.6, 7.4
//! expect: run
//! output: 1
//!   0
//!   -1
//! notes: Harvested from the #9483 review (r43-rev-m196-9483, probe
//!   a10_enum_ext). Trace: Mk(Green) binds o.Idx over the copied Green, which
//!   returns 1; Mk(Red) returns 0; Mk(null) takes the lambda, -1.
module Conf;

import System;

public enum Color
  Red, Green;
  public method Idx(): int
    if this = Color.Green then return 1; end;
    return 0;
  end Idx;
end Color;

public class Program
  private static method Mk(o: Color?): () -> int
    if o is not null then
      var f: () -> int := o.Idx;
      return f;
    end;
    return lambda() => -1;
  end Mk;

  public static method Main()
    Console.WriteLine(Mk(Color.Green)());
    Console.WriteLine(Mk(Color.Red)());
    Console.WriteLine(Mk(null)());
  end Main;
end Program;
