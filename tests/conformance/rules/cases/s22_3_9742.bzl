//! case: s22_3_9742
//! doc: spec
//! section: 22.3
//! title: a string ref slot over one array element takes another element's string on normal return
//! rule: on **normal return** the setter is called once with the slot's final value
//! cites: 22.3, 28.9
//! expect: run
//! output: z199
//!   z199
//! notes: Harvested from the #9606 review (r43-rev-c148-9606, probe r03_other). Cp copies its by-value
//!   argument t (the string held at xs[1]) into the slot; on normal return the setter stores that
//!   string at xs[0]. After the last iteration (i = 199) both elements read z199.
module Conf;

public class Program
  public static method Cp(ref s: string, t: string)
    s := t;
  end Cp;

  public static method Main(): int
    var xs: Array<string> := ["a" + "b", "c" + "d"];
    for var i in 0 ..< 200 do
      xs[1] := "z" + i.ToString();
      Cp(ref xs[0], xs[1]);
    end for;
    Console.WriteLine(xs[0]);
    Console.WriteLine(xs[1]);
    return 0;
  end Main;
end Program;
