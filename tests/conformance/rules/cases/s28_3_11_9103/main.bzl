//! case: s28_3_11_9103
//! doc: spec
//! section: 28.3.11
//! title: a named source passed twice to an imported IEnumerable formal is disposed once at scope end
//! rule: The discharge requirement above governs *named* owned values — locals, fields, and parameters.
//! cites: 28.3.1, 28.2, 28.10
//! expect: run
//! output: 1600
//!   200
//!   200
//! notes: Harvested from the #9852 review (r43-rev-c274-9852, probe H named borrowed). A named `using
//!   var` source is not an unbound temporary: both Run calls borrow it, and it is disposed once at the
//!   end of the loop body. Each call returns 4, so t = 200 * 8 = 1600 and made = freed = 200. A
//!   compiler that disposed the source at the first call's boundary would free it twice or read it
//!   freed. Control for s28_3_11_9100..9102.
module Conf;
import Lib;

public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      using var s := new TSource();
      t := t + Runner.Run(s) + Runner.Run(s);
    end for;
    Console.WriteLine(t.ToString());
    Console.WriteLine(Stats.made.ToString());
    Console.WriteLine(Stats.freed.ToString());
    return 0;
  end Main;
end Program;
