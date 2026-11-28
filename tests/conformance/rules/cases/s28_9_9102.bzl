//! case: s28_9_9102
//! doc: spec
//! section: 28.9
//! title: a by-value record parameter with a nullable string field reassigned and stored keeps its string
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 22.3, 17.6, 9.7
//! expect: run
//! stdout: 4
//! notes: Harvested from the #9847 review (r43-rev-c267-9847, probe r06_nullable_byvalue). Put
//!   reassigns its by-value parameter r to RN(s, 2) and stores it into a field. The last pass has i =
//!   199, so the string is "p199" and its length is 4.
module Conf;

public record RN(s: string?, k: int);

public class Sink
  public KeepN: RN := new RN(null, 0);
  public constructor() end constructor;
end Sink;

public class Program
  public static method Put(s: string?, r: RN, k: Sink)
    r := new RN(s, 2);
    k.KeepN := r;
  end Put;

  public static method Main(): int
    using var k := new Sink();
    for var i in 0 ..< 200 do
      Put("p" + i.ToString(), new RN(null, 0), k);
    end for;
    Console.WriteLine(k.KeepN.s!.Length.ToString());
    return 0;
  end Main;
end Program;
