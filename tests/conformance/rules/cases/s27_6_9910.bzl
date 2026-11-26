//! case: s27_6_9910
//! doc: spec
//! section: 27.6
//! title: a method reference over a narrowed nullable generic choice with a
//!   string payload, 100 times
//! rule: the instance is captured at formation — by reference for class- or
//!   interface-typed receivers, by copy for value-shaped receivers
//! cites: 27.6, 7.4, 35.4
//! expect: run
//! stdout: 100
//! notes: Harvested from the #9483 review (r43-rev-m196-9483, probe
//!   a9_generic_choice). Trace: per iteration Some("x" + i) reports IsSome true
//!   (+1), None reports false, null takes the lambda (false); 100 iterations,
//!   100.
module Conf;

import System;

public choice Opt<T>
  Some(v: T),
  None;
  public method IsSome(): bool => (case this of Some(v) => true, None => false);
end Opt;

public class Program
  private static method Mk(o: Opt<string>?): () -> bool
    if o <> null then
      var f: () -> bool := o.IsSome;
      return f;
    end;
    return lambda() => false;
  end Mk;

  public static method Main()
    var n := 0;
    var i := 0;
    while i < 100 do
      if Mk(Opt<string>.Some("x" + i.ToString()))() then n := n + 1; end;
      if Mk(Opt<string>.None)() then n := n + 100; end;
      if Mk(null)() then n := n + 10000; end;
      i := i + 1;
    end;
    Console.WriteLine(n);
  end Main;
end Program;
