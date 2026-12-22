//! case: s28_9_9996
//! doc: spec
//! section: 28.9
//! title: a string held by an Object component outlives the constructor argument
//! rule: a runtime-managed value is not reclaimed while any live location refers to it — a local
//!   in scope
//! cites: 28.9, 8.6
//! expect: run
//! output: 200
//! notes: Harvested from the rv-9950 review (probe c05), rewritten to count the reads that still
//!   match.
module Conf;
import System;
public record RD
  public readonly property S: string;
  public readonly property N: Object;
  public constructor(s: string) S := s.Trim(); N := s; end constructor;
end RD;
public class Program
  public static method Mk(i: int): string => "payload-" + i.ToString();

  public static method Main()
    var ok := 0;
    for var i in 0..<200 do
      var r := new RD(Mk(i));
      var y := Mk(i + 1000);
      if r.N.ToString() = Mk(i) and r.S = Mk(i) and y = Mk(i + 1000) then ok := ok + 1; end if;
    end for;
    Console.WriteLine(ok);
  end Main;
end Program;
