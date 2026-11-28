//! case: s28_9_9100
//! doc: spec
//! section: 28.9
//! title: a by-value record parameter reassigned in a finally block reads back the new string
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 22.3, 17.6, 9.7
//! expect: run
//! stdout: 690
//! notes: Harvested from the #9847 review (r43-rev-c267-9847, probe r10_finally_read_only). Put
//!   reassigns its by-value parameter r in a finally block and then reads r.s, so each call returns the
//!   length of "p" + i: 10 values of length 2, 90 of length 3 and 100 of length 4, which is 20 + 270 +
//!   400 = 690. Leak-free on the fixed compiler; the base failure is a use-after-free of the string the
//!   record holds.
module Conf;

public record RS(s: string, k: int);

public class Program
  public static method Quiet() end Quiet;

  public static method Put(s: string, r: RS): int
    try
      Quiet();
    finally
      r := new RS(s, 2);
    end try;
    return r.s.Length;
  end Put;

  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Put("p" + i.ToString(), new RS("", 0));
    end for;
    Console.WriteLine(t.ToString());
    return 0;
  end Main;
end Program;
