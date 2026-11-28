//! case: s28_3_9_9555
//! doc: spec
//! section: 28.3.9
//! title: the per-pass alias shape of the #8988 / #9678 repro is admitted when the alias is last
//!   read first
//! rule: A borrow is *live* at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 28.3, 28.11
//! expect: run
//! stdout: 4200
//! issue: 9678
//! notes: Harvested from the #9678 review (r43-rev-c200-9678, probe l03_loop_alias_return_acc).
//!   Hand trace: 3 reads of 7 is 21 per call; 200 calls print 4200.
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
      acc := acc + b.N;
      a := new Res();
    end;
    return acc;
  end Step;

  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Program.Step();
    end;
    Console.WriteLine(t);
  end Main;
end Program;
