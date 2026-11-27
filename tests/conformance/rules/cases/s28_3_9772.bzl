//! case: s28_3_9772
//! doc: spec
//! section: 28.3
//! title: reassigning the source while a borrow is still read as a later range bound is rejected
//! rule: A borrow is *live* at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 28.3.9, 28.3
//! expect: reject
//! diagnostic: consume
//! notes: Pins #9576 (fix 52c3cfaa9): the later use of the borrow sits inside a case position the
//!   consume-site pre-scan once skipped. Twin: s28_3_9762.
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
    a := new Res();
    for var q in 0 ..< b.N do
      acc := acc + 1;
    end for;
    a.Dispose();
    Console.WriteLine(acc);
  end Main;
end Program;
