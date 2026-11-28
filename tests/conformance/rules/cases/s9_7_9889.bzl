//! case: s9_7_9889
//! doc: spec
//! section: 9.7
//! title: a record built from a string parameter and passed to a non-keeping callee reads its length
//!   (control)
//! rule: do not make the record borrow-bearing because runtime-managed values have unbounded lifetime by
//!   construction
//! cites: 9.7, 28.9
//! expect: run
//! output: 690
//! notes: Harvested from the #9771 review (r43-rev-c242-9771, probe w09_onward_nonkeeping_callee). Control
//!   (green before the fix too; the probe printed a constant, this version prints the sum). Trace:
//!   "p<i>" has Length 2 for i 0-9, 3 for 10-99 and 4 for 100-199: 10*2 + 90*3 + 100*4 = 690.
module Conf;

public record RS(s: string, k: int);

public class Program
  public static method Look(r: RS): int => r.s.Length;

  public static method Put(s: string): int => Look(new RS(s, 2));

  public static method Main(): int
    var i := 0;
    var total := 0;
    while i < 200 do
      total := total + Put("p" + i.ToString());
      i := i + 1;
    end;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
