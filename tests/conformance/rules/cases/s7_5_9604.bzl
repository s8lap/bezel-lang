//! case: s7_5_9604
//! doc: spec
//! section: 7.5
//! title: a ?. call over a nullable TextWriter local writes when non-null and writes nothing when
//!   null
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5
//! expect: run
//! stdout: a
//! notes: Harvested from rev-m108 (s7_5_CAND2).
module Conf;
import System.IO;
// trace: w1 is Console.Out (non-null): w1?.Write(s) performs the access and writes "a". w2 is
//   null: w2?.Write(t) returns null and performs nothing, so "b" is never written. Output "a".

public class Program
  public static method Pick(b: bool, none: TextWriter?): TextWriter?
    if b then return Console.Out; end;
    return none;
  end Pick;

  public static method Main()
    var s := $"a";
    var t := $"b";
    var w1: TextWriter? := Pick(true, null);
    var w2: TextWriter? := Pick(false, null);
    w1?.Write(s);
    w2?.Write(t);
  end Main;
end Program;
