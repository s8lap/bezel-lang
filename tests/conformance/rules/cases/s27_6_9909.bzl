//! case: s27_6_9909
//! doc: spec
//! section: 27.6
//! title: a method reference over a narrowed nullable record with a string
//!   component, 200 times
//! rule: the instance is captured at formation — by reference for class- or
//!   interface-typed receivers, by copy for value-shaped receivers
//! cites: 27.6, 7.4, 28.9
//! expect: run
//! stdout: 2180
//! notes: Harvested from the #9483 review (r43-rev-m196-9483, probe
//!   a1_record_string_loop). Trace: Desc is Name + ":" + X, whose length is 2 +
//!   2d for a d-digit i: 10 values of d=1 give 40, 90 of d=2 give 540, 100 of d=3
//!   give 800, 1380 in all; the null side is "none", 4 * 200 = 800; 2180. The
//!   leak side of the review is not observable here.
module Conf;

import System;

public record Pt(Name: string, X: int)
  public method Desc(): string => Name + ":" + X.ToString();
end Pt;

public class Program
  private static method Make(o: Pt?): () -> string
    if o <> null then
      var f: () -> string := o.Desc;
      return f;
    end;
    return lambda() => "none";
  end Make;

  public static method Main()
    var total := 0;
    var i := 0;
    while i < 200 do
      var f := Make(new Pt("p" + i.ToString(), i));
      var g := Make(null);
      total := total + f().Length + g().Length;
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
