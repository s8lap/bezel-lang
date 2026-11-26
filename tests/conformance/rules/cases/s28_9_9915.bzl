//! case: s28_9_9915
//! doc: spec
//! section: 28.9
//! title: an Object local bound from a narrowed nullable string parameter reads
//!   the string, 200 times
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9, 7.4
//! expect: run
//! output: 690
//!   7
//! notes: Harvested from the #9467 review (r43-rev-m199-9467, shape of probes
//!   q03/q13/s07, rewritten with the source narrowed non-null so the only
//!   question is the bind). Trace: Len("s" + i) is 1 + the digits of i, 2 for 10
//!   values, 3 for 90, 4 for 100, 20 + 270 + 400 = 690; Len(null) skips the bind
//!   and returns 7.
module Conf;

import System;

public class Make
  public static method Str(n: int): string => "s" + n.ToString();
  public static method Opt(n: int): string? => "s" + n.ToString();
end Make;

public class Holder
  public method Len(x: string?): int
    if x <> null then
      var o: Object := x;
      return o.ToString().Length;
    end;
    return 7;
  end Len;
end Holder;

public class Program
  public static method Main(): int
    var h := new Holder();
    var total := 0;
    var i := 0;
    while i < 200 do
      var s := Make.Str(i);
      total := total + h.Len(s);
      i := i + 1;
    end;
    Console.WriteLine(total);
    Console.WriteLine(h.Len(null));
    return 0;
  end Main;
end Program;
