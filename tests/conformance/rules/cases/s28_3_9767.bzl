//! case: s28_3_9767
//! doc: spec
//! section: 28.3
//! title: a case statement scrutinee read, then the source reassigned inside an arm, is admitted
//! rule: A borrow is *live* at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 28.3.9, 28.3
//! expect: run
//! stdout: 3
//! notes: Pins #9576 (fix 52c3cfaa9), reviewer probe p05: admitting twin, the borrow's last use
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
    var b := a;
    case b.N of
      7 => do
        a := new Res();
        acc := acc + 3;
      end,
      _ => acc := acc + 1
    end case;
    a.Dispose();
    Console.WriteLine(acc);
  end Main;
end Program;
