//! case: s28_3_9768
//! doc: spec
//! section: 28.3
//! title: a borrow declared and dying inside a case arm does not freeze the source after the case
//! rule: A borrow is *live* at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 28.3.9, 28.3
//! expect: run
//! stdout: 7
//! notes: Pins #9576 (fix 52c3cfaa9), reviewer probe q02: admitting twin, the borrow's last use
//!   precedes the consume.
module Conf;

public class Res
  public N: int := 7;
  public constructor()
  end constructor;
end Res;

public class Program
  public static method Main()
    var acc := 0;
    var a := new Res();
    var j := 0;
    case j of
      0 => do
        var b := a;
        acc := acc + b.N;
      end,
      _ => do
        acc := acc + 1;
      end
    end case;
    a := new Res();
    a.Dispose();
    Console.WriteLine(acc);
  end Main;
end Program;
