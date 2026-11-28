//! case: s28_3_9_9552
//! doc: spec
//! section: 28.3.9
//! title: a body-local alias read before a `break` or `continue` does not freeze the reassignment
//! rule: A borrow is *live* at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 28.3, 28.11
//! expect: run
//! stdout: 7000
//! issue: 9678
//! notes: Harvested from the #9678 review (r43-rev-c200-9678, probe a03_break_continue). No path
//!   from the reassignment reaches a read of the old b: every path back to the loop head
//!   re-declares b first. Hand trace: 4 passes (the `break` never fires) add 7 each, 28,
//!   plus 7, is 35 per call; 200 calls print 7000.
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
    for var j in 0 ..< 4 do
      var b := a;
      if b.N > 100 then break; end;
      acc := acc + b.N;
      if j = 1 then continue; end;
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
