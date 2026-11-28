//! case: s28_3_11_9104
//! doc: spec
//! section: 28.3.11
//! title: a fresh imported-class source at a generic imported IEnumerable formal is disposed once
//! rule: in which it is produced, after every use of it within that expression has completed
//! cites: 28.3.1, 28.2, 29.11
//! expect: run
//! output: 800
//!   200
//!   200
//! notes: Harvested from the #9852 review (r43-rev-c274-9852, probe I generic). Gen<int>(new TSource())
//!   passes the unbound temporary at a formal IEnumerable<T> of an imported generic method. Each call
//!   returns 4, so t = 800; the temporary is disposed once after the call, so made = freed = 200.
module Conf;
import Lib;

public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Runner.Gen<int>(new TSource());
    end for;
    Console.WriteLine(t.ToString());
    Console.WriteLine(Stats.made.ToString());
    Console.WriteLine(Stats.freed.ToString());
    return 0;
  end Main;
end Program;
