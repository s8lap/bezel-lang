//! case: s28_3_9_9550
//! doc: spec
//! section: 28.3.9
//! title: a body-local alias read before the owner is reassigned does not freeze it (property
//!   read)
//! rule: A borrow is *live* at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 28.3, 28.11
//! expect: run
//! stdout: 9800
//! issue: 9678
//! notes: Harvested from the #9678 review (r43-rev-c200-9678, probe a01_getter). Each pass
//!   re-declares b from the owner before reading it, so the back edge reaches a fresh b: the
//!   old borrow has no later use. Hand trace: 3 passes of 14, plus the final N of 7, is 49
//!   per call; 200 calls print 9800.
module Conf;

public class Res
  public N: int := 7;
  public constructor() end constructor;
  public property Twice: int => this.N * 2;
end Res;

public class Program
  public static method Step(): int
    var acc := 0;
    var a := new Res();
    for var j in 0 ..< 3 do
      var b := a;
      acc := acc + b.Twice;
      a := new Res();
    end;
    return acc + a.N;
  end Step;

  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Program.Step();
    end;
    Console.WriteLine(t);
  end Main;
end Program;
