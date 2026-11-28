//! case: s22_3_9101
//! doc: spec
//! section: 22.3
//! title: a record stored through a ref parameter lands in the caller location and outlives the call
//! rule: the store `n := c` being an ordinary store to the parameter, which lands in the caller's
//!   location whatever that location held meanwhile
//! cites: 22.3, 7.4, 28.9
//! expect: run
//! stdout: 6
//! notes: Harvested from the #9847 review (r43-rev-c267-9847, probe r01_ref_twice). Mk assigns its ref
//!   parameter twice; the caller then stores the local into a field. The last pass has i = 199, so the
//!   stored record is RS("p199", 2) and the line is 4 + 2 = 6.
module Conf;

public record RS(s: string, k: int);

public class Sink
  public KeepR: RS := new RS("", 0);
  public KeepS: string := "";
  public constructor() end constructor;
end Sink;

public class Program
  public static method Mk(s: string, ref r: RS)
    r := new RS(s, 1);
    r := new RS(s, 2);
  end Mk;

  public static method Main(): int
    using var k := new Sink();
    for var i in 0 ..< 200 do
      var r := new RS("", 0);
      Mk("p" + i.ToString(), ref r);
      k.KeepR := r;
    end for;
    Console.WriteLine((k.KeepR.s.Length + k.KeepR.k).ToString());
    return 0;
  end Main;
end Program;
