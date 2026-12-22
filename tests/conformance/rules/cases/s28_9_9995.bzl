//! case: s28_9_9995
//! doc: spec
//! section: 28.9
//! title: a fresh string argument held by a nullable string component is still readable
//! rule: a runtime-managed value is not reclaimed while any live location refers to it — a local
//!   in scope
//! cites: 28.9
//! expect: run
//! output: 200
//! notes: Harvested from the rv-9950 review (probe c02), rewritten to count the reads that still
//!   match.
module Conf;
import System;
public record RD
  public readonly property N: string?;
  public constructor(s: string) N := s; end constructor;
end RD;
public class Program
  public static method Mk(i: int): string => "payload-" + i.ToString();

  public static method Main()
    var ok := 0;
    for var i in 0..<200 do
      var r := new RD(Mk(i));
      var y := Mk(i + 1000);
      if (r.N ?? "none") = Mk(i) and y = Mk(i + 1000) then ok := ok + 1; end if;
    end for;
    Console.WriteLine(ok);
  end Main;
end Program;
