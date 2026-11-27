//! case: s28_3_9765
//! doc: spec
//! section: 28.3
//! title: a case arm that reads the borrow and then reassigns the source in the same arm is
//!   admitted
//! rule: A borrow is *live* at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 28.3.9, 28.3
//! expect: run
//! stdout: 7
//! notes: Pins #9576 (fix 52c3cfaa9), reviewer probe p03: admitting twin, the borrow's last use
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
    var b := a;
    case j of
      0 => do
        acc := acc + b.N;
        a := new Res();
      end,
      _ => do
        acc := acc + 2;
      end
    end case;
    a.Dispose();
    Console.WriteLine(acc);
  end Main;
end Program;
