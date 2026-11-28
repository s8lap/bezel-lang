//! case: s28_3_11_9105
//! doc: spec
//! section: 28.3.11
//! title: a fresh imported-class source passed to an imported method on a temporary receiver is disposed once
//! rule: in which it is produced, after every use of it within that expression has completed
//! cites: 28.3.1, 28.2, 29.11
//! expect: run
//! output: 800
//!   200
//!   200
//! notes: Harvested from the #9852 review (r43-rev-c274-9852, probe J temp receiver). (new
//!   Box()).Take(new TSource()) has two unbound temporaries, the receiver and the argument. Each call
//!   returns 4, so t = 800; the TSource is disposed once at the end of the statement, so made = freed =
//!   200.
module Conf;
import Lib;

public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + (new Box()).Take(new TSource());
    end for;
    Console.WriteLine(t.ToString());
    Console.WriteLine(Stats.made.ToString());
    Console.WriteLine(Stats.freed.ToString());
    return 0;
  end Main;
end Program;
