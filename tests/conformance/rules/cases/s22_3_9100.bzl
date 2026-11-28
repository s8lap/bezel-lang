//! case: s22_3_9100
//! doc: spec
//! section: 22.3
//! title: a string read from a reassigned by-value record parameter and stored in a field stays valid
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9, 17.6, 9.7
//! expect: run
//! stdout: 4
//! notes: Harvested from the #9847 review (r43-rev-c267-9847, probe r15_param_field_stored). Put
//!   reassigns its by-value parameter r and stores r.s into the Sink field after the caller's argument
//!   temporaries are gone. The last call has i = 199, so KeepS is "p199" and its length is 4.
module Conf;

public record RS(s: string, k: int);

public class Sink
  public KeepR: RS := new RS("", 0);
  public KeepS: string := "";
  public constructor() end constructor;
end Sink;

public class Program
  public static method Put(s: string, r: RS, k: Sink)
    r := new RS(s, 2);
    k.KeepS := r.s;
  end Put;

  public static method Main(): int
    using var k := new Sink();
    for var i in 0 ..< 200 do
      Put("p" + i.ToString(), new RS("", 0), k);
    end for;
    Console.WriteLine(k.KeepS.Length.ToString());
    return 0;
  end Main;
end Program;
