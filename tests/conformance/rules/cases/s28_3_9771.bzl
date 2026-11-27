//! case: s28_3_9771
//! doc: spec
//! section: 28.3
//! title: reassigning the source while a borrow is still read in a later case guard is rejected
//! rule: A borrow is *live* at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 28.3.9, 28.3
//! expect: reject
//! diagnostic: consume
//! notes: Pins #9576 (fix 52c3cfaa9): the later use of the borrow sits inside a case position the
//!   consume-site pre-scan once skipped. Twin: s28_3_9761.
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
    a := new Res();
    case j of
      _ when b.N > 3 => acc := acc + 1,
      _ => acc := acc + 2
    end case;
    a.Dispose();
    Console.WriteLine(acc);
  end Main;
end Program;
