//! case: s28_3_11_9301
//! doc: spec
//! section: 28.3.11
//! title: an imported owned-call source in a ?. call is produced only when the receiver is non-null
//! rule: and a temporary whose producing subexpression never ran was never produced
//! cites: 7.5, 28.3.11, 29.11
//! expect: run
//! output: 13568
//!   live=0 made=67
//! notes: Harvested from the #9856 review (r43-rev-c279-9856, probe p1b_alt_nonnull_first). TSource is an
//!   imported user IEnumerable<int> class whose destructor decrements TSource.live and whose constructor
//!   bumps live and made; Lib.Box's methods take plain (borrowed) IEnumerable<int> formals. Runner.Make()
//!   returns an owned TSource. The receiver is null except when i mod 3 = 0 (67 of the 200 iterations: 0,
//!   3, ..., 198), so by 7.5 the argument call runs 67 times only. Null: 133 x 100 = 13300. Non-null: 67
//!   x 4 = 268. made = 67 and live = 0. The base failure is a segmentation fault inside the imported
//!   callee.
module Conf;
import Lib;

public class Program
  public static method Main()
    var total := 0;
    using var keep := new Box();
    var r: Box? := null;
    for var i in 0 ..< 200 do
      if i mod 3 = 0 then
        r := keep;
      else
        r := null;
      end if;
      total := total + (r?.Take(Runner.Make()) ?? 100);
    end for;
    Console.WriteLine(total.ToString());
    Console.WriteLine("live=" + TSource.live.ToString() + " made=" + TSource.made.ToString());
  end Main;
end Program;
