//! case: s28_3_9774
//! doc: spec
//! section: 28.3
//! title: a case expression arm that transfers the source while a borrow of it is read later is
//!   rejected
//! rule: A borrow is *live* at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 28.3.9, 28.3, 19.2
//! expect: reject
//! diagnostic: consume
//! notes: Reviewer probe r02 of #9576 (fix 52c3cfaa9): the marked transfer `move a` as an arm
//!   result (19.2) is a consume site; the same program with a plain `var k := move a;` is rejected
//!   on every revision.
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
    var k := (case j of 0 => move a, _ => new Res());
    acc := acc + b.N + k.N;
    Console.WriteLine(acc);
  end Main;
end Program;
