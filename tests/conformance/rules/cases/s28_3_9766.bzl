//! case: s28_3_9766
//! doc: spec
//! section: 28.3
//! title: a case expression scrutinee read before the source is reassigned is admitted
//! rule: A borrow is *live* at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 28.3.9, 28.3
//! expect: run
//! stdout: 1
//! notes: Pins #9576 (fix 52c3cfaa9), reviewer probe p04: admitting twin, the borrow's last use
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
    var k := (case b.N of 7 => 1, _ => 2);
    a := new Res();
    acc := acc + k;
    a.Dispose();
    Console.WriteLine(acc);
  end Main;
end Program;
