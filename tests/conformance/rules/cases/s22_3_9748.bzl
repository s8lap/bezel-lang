//! case: s22_3_9748
//! doc: spec
//! section: 22.3
//! title: a ref argument over an array element takes a literal string the callee stores on normal return
//! rule: on **normal return** the setter is called once with the slot's final value
//! cites: 22.3, 28.9
//! expect: run
//! stdout: lit
//! notes: Harvested from the #9606 review (r43-rev-c148-9606, probe r01_lit). Each iteration replaces the
//!   element with a freshly built string, then SetLit's write `s := "lit"` is stored back by the
//!   setter on normal return. After the last call the element reads lit.
module Conf;

public class Program
  public static method SetLit(ref s: string)
    s := "lit";
  end SetLit;

  public static method Main(): int
    var xs: Array<string> := ["a" + "b", "c" + "d"];
    for var i in 0 ..< 200 do
      xs[0] := "q" + i.ToString();
      SetLit(ref xs[0]);
    end for;
    Console.WriteLine(xs[0]);
    return 0;
  end Main;
end Program;
