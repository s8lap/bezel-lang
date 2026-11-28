//! case: s28_3_11_9102
//! doc: spec
//! section: 28.3.11
//! title: a fresh new and an owned-call result at two imported IEnumerable formals are each disposed once
//! rule: in which it is produced, after every use of it within that expression has completed
//! cites: 28.3.1, 28.2, 29.11
//! expect: run
//! output: 1600
//!   400
//!   400
//! notes: Harvested from the #9852 review (r43-rev-c274-9852, probe E two fresh/ownedcall). Two(new
//!   TSource(), Make()) passes two unbound owned temporaries, one a `new` and one an owned call result,
//!   at non-owned formals. Each call returns 4 + 4 = 8, so t = 1600; each temporary is disposed once at
//!   the end of its full expression, so made = freed = 400.
module Conf;
import Lib;

public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Runner.Two(new TSource(), Runner.Make());
    end for;
    Console.WriteLine(t.ToString());
    Console.WriteLine(Stats.made.ToString());
    Console.WriteLine(Stats.freed.ToString());
    return 0;
  end Main;
end Program;
