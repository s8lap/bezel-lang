//! case: s7_5_9966
//! doc: spec
//! section: 7.5
//! title: an optional chain on a null SerializationException yields null for each location property
//! rule: `x?.M` returns null if `x` is null
//! cites: 7.5, 2.15
//! expect: run
//! output: True
//!   True
//!   -5
//! notes: Harvested from the #9510/#9511 review (r43-rev-c307-f6json). Probe s2_null_receiver (the
//!   plain-typed receiver spelling only; the type-parameter-bound receiver is #9941 and is not
//!   harvested). e is a null SerializationException?, so e?.Offset, e?.Line and e?.Column are
//!   null. Trace: True, True, then the coalesce arm -5.
//! issue: 3054
module Conf;

import System.Serialization;

public class Program
  static method Get(e: SerializationException?): SerializationException?
    return e;
  end Get;
  public static method Main()
    var e := Get(null);
    var o: long? := e?.Offset;
    var l: int? := e?.Line;
    Console.WriteLine(o = null);
    Console.WriteLine(l = null);
    Console.WriteLine(e?.Column ?? -5);
  end Main;
end Program;
