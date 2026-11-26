//! case: s28_9_9917
//! doc: spec
//! section: 28.9
//! title: an Object local bound from a fresh nullable string producer narrowed
//!   non-null, 200 times
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9, 7.4
//! expect: run
//! stdout: 690
//! notes: Harvested from the #9467 review (r43-rev-m199-9467, shape of probes
//!   q03/q13/s07, rewritten with the source narrowed non-null so the only
//!   question is the bind). The source is a fresh `string?` producer result held
//!   in a local, narrowed, then bound; the bind must not double-retain nor
//!   release the producer's reference. Trace: the same 690.
module Conf;

import System;

public class Make
  public static method Str(n: int): string => "s" + n.ToString();
  public static method Opt(n: int): string? => "s" + n.ToString();
end Make;

public class Program
  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 200 do
      var s := Make.Opt(i);
      if s <> null then
        var o: Object := s;
        total := total + o.ToString().Length;
      end;
      i := i + 1;
    end;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
