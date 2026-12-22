//! case: s28_9_9994
//! doc: spec
//! section: 28.9
//! title: a string stored by the primary constructor of a combined record stays the caller's
//! rule: a runtime-managed value is not reclaimed while any live location refers to it — a local
//!   in scope
//! cites: 28.9, 9.3
//! expect: run
//! output: 400
//! notes: Harvested from the rv-9950 review (probe b01), rewritten to count the reads that still
//!   match.
module Conf;
import System;
public record RD(S: string)
  public constructor(n: int) S := n.ToString() + "x"; end constructor;
end RD;
public class Program
  public static method Mk(i: int): string => "payload-" + i.ToString();

  public static method Main()
    var ok := 0;
    for var i in 0..<200 do
      var x := Mk(i);
      do
        var r := new RD(x);
        if r.S = x then ok := ok + 1; end if;
      end;
      var y := Mk(i + 1000);
      if x = Mk(i) and y = Mk(i + 1000) then ok := ok + 1; end if;
    end for;
    Console.WriteLine(ok);
  end Main;
end Program;
