//! case: s7_4_9926
//! doc: spec
//! section: 7.4
//! title: a method reference over an un-narrowed nullable choice receiver is a
//!   compile error
//! rule: Member access, method calls, and indexing on a nullable value are
//!   compile errors unless the compiler has narrowed it to non-null
//! cites: 7.4, 27.6
//! expect: reject
//! diagnostic: nullable
//! notes: Harvested from the #9483 review (r43-rev-m196-9483, probe
//!   a7_unnarrowed_reject). The local holds the null it was assigned, so it is
//!   never narrowed to non-null. The accepting twins are the five cases
//!   s27_6_9905 to s27_6_9910, which narrow first. The wording is reported, not
//!   gated.
module Conf;

import System;

public choice Shape
  Circle(r: int),
  Named(n: string);
  public method Size(): int => (case this of Named(n) => n.Length, Circle(r) => r);
end Shape;

public class Program
  public static method Main()
    var o: Shape? := null;
    var f: () -> int := o.Size;
    Console.WriteLine(f());
  end Main;
end Program;
