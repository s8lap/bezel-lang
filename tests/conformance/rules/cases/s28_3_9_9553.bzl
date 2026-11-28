//! case: s28_3_9_9553
//! doc: spec
//! section: 28.3.9
//! title: a `const` body-local alias in a `while` body does not freeze a reassignment after its
//!   last read
//! rule: A borrow is *live* at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 28.3, 28.11
//! expect: run
//! stdout: 5600
//! issue: 9678
//! notes: Harvested from the #9678 review (r43-rev-c200-9678, probe a04_const_holder_while). The
//!   `const` alias is re-bound on every pass before its only read. Hand trace: 3 reads of 7,
//!   plus 7, is 28 per call; 200 calls print 5600.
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
    var j := 0;
    while j < 3 do
      const b := a;
      acc := acc + b.N;
      a := new Res();
      j := j + 1;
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
