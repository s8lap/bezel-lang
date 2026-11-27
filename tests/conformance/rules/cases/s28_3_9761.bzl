//! case: s28_3_9761
//! doc: spec
//! section: 28.3
//! title: a borrow read only in a case guard is dead before the source is reassigned
//! rule: A borrow is *live* at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 28.3.9, 28.3
//! expect: run
//! stdout: 1
//! notes: Pins #9576 (fix 52c3cfaa9), reviewer probe o08: admitting twin, the borrow's last use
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
    var j := 1;
    var b := a;
    case j of
      _ when b.N > 3 => acc := acc + 1,
      _ => acc := acc + 2
    end case;
    a := new Res();
    a.Dispose();
    Console.WriteLine(acc);
  end Main;
end Program;
