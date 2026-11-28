//! case: s9_7_9890
//! doc: spec
//! section: 9.7
//! title: a record local built from a string parameter and read by a user callee reads its length
//!   (control)
//! rule: do not make the record borrow-bearing because runtime-managed values have unbounded lifetime by
//!   construction
//! cites: 9.7, 28.9
//! expect: run
//! output: 690
//! notes: Harvested from the #9771 review (r43-rev-c242-9771, probe v01d_user_reader). Control (green
//!   before the fix too; the probe printed a constant, this version prints the sum). Trace: the same
//!   lengths as the previous case, 690.
module Conf;

public record RS(s: string, k: int);

public class Program
  public static method Show(r: RS): int => r.s.Length;

  public static method Put(s: string): int
    var r := new RS(s, 2);
    return Show(r);
  end Put;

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
