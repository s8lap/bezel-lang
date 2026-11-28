//! case: s9_7_9892
//! doc: spec
//! section: 9.7
//! title: records built from a string parameter and added to an Array keep their strings valid (control)
//! rule: do not make the record borrow-bearing because runtime-managed values have unbounded lifetime by
//!   construction
//! cites: 9.7, 28.9
//! expect: run
//! output: 4
//! notes: Harvested from the #9771 review (r43-rev-c242-9771, probe v19_arr_add). Control (green before
//!   the fix too). Trace: element 199 was built from "p199"; Length 4.
module Conf;

public record RS(s: string, k: int);

public class Program
  public static method Put(a: Array<RS>, s: string)
    a.Add(new RS(s, 2));
  end Put;

  public static method Main(): int
    var l := new Array<RS>();
    var i := 0;
    while i < 200 do
      Put(l, "p" + i.ToString());
      i := i + 1;
    end;
    Console.WriteLine(l[199].s.Length.ToString());
    return 0;
  end Main;
end Program;
