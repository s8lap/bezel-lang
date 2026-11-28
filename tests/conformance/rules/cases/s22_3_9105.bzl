//! case: s22_3_9105
//! doc: spec
//! section: 22.3
//! title: an out record with a nullable string field is copied out and its string stays valid
//! rule: on normal return the slot's value is copied to the caller's recipient
//! cites: 22.3, 22.4, 28.9
//! expect: run
//! stdout: 4
//! notes: Harvested from the #9847 review (r43-rev-c267-9847, probe r05_nullable_out). Mk assigns RN(s,
//!   2) to its out parameter on every pass; the caller stores it in a field. The last pass has i = 199,
//!   so the string is "p199" and its length is 4.
module Conf;

public record RN(s: string?, k: int);

public class Sink
  public KeepN: RN := new RN(null, 0);
  public constructor() end constructor;
end Sink;

public class Program
  public static method Mk(s: string?, out r: RN)
    r := new RN(s, 2);
  end Mk;

  public static method Main(): int
    using var k := new Sink();
    for var i in 0 ..< 200 do
      Mk("p" + i.ToString(), out var r);
      k.KeepN := r;
    end for;
    Console.WriteLine(k.KeepN.s!.Length.ToString());
    return 0;
  end Main;
end Program;
