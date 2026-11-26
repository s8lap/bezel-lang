//! case: s28_9_9916
//! doc: spec
//! section: 28.9
//! title: an Object alias of a narrowed nullable string stored in a field, 200
//!   times
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9, 7.4
//! expect: run
//! stdout: 690
//! notes: Harvested from the #9467 review (r43-rev-m199-9467, shape of probes
//!   q03/q13/s07, rewritten with the source narrowed non-null so the only
//!   question is the bind). This is the issue's own shape (bind, then store into
//!   a field); the caller's string goes out of scope before the field is read.
//!   Trace: the field holds the string "s" + i, so Len() sums 690 as in the
//!   previous case.
module Conf;

import System;

public class Make
  public static method Str(n: int): string => "s" + n.ToString();
  public static method Opt(n: int): string? => "s" + n.ToString();
end Make;

public class Holder
  public P: Object? := null;

  public method Keep(x: string?)
    if x <> null then
      var o: Object := x;
      this.P := o;
    end;
  end Keep;

  public method Len(): int
    if this.P <> null then
      return this.P!.ToString().Length;
    end;
    return 0;
  end Len;
end Holder;

public class Program
  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 200 do
      var h := new Holder();
      do
        var s := Make.Str(i);
        h.Keep(s);
      end;
      total := total + h.Len();
      i := i + 1;
    end;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
