//! case: s28_9_9997
//! doc: spec
//! section: 28.9
//! title: a borrowed string assigned over a record component does not free the local
//! rule: a runtime-managed value is not reclaimed while any live location refers to it — a local
//!   in scope
//! cites: 28.9
//! expect: run
//! output: 200
//! notes: Harvested from the rv-9950 review (probe g02), rewritten to count the reads that still
//!   match.
module Conf;
import System;
public record RD
  public property S: string;
  public constructor(s: string) S := s.Trim(); end constructor;
end RD;
public class Program
  public static method Mk(i: int): string => "payload-" + i.ToString();

  public static method Main()
    var ok := 0;
    for var i in 0..<200 do
      var x := Mk(i + 1);
      do
        var r := new RD(Mk(i));
        r.S := x;
        if r.S = x then ok := ok + 1; end if;
      end;
      var y := Mk(i + 1000);
      if x <> Mk(i + 1) or y <> Mk(i + 1000) then ok := ok - 1; end if;
    end for;
    Console.WriteLine(ok);
  end Main;
end Program;
