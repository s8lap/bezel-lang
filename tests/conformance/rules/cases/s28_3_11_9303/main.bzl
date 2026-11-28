//! case: s28_3_11_9303
//! doc: spec
//! section: 28.3.11
//! title: a lazy query and an Array at a ?. call IEnumerable formal run only on the non-null receiver
//! rule: and a temporary whose producing subexpression never ran was never produced
//! cites: 7.5, 28.3.11, 29.11
//! expect: run
//! output: 201100
//!   live=1 made=1
//! notes: Harvested from the #9856 review (r43-rev-c279-9856, probe p15_lazy_range (lazy and Array arguments
//!   only)). TSource is an imported user IEnumerable<int> class whose destructor decrements TSource.live
//!   and whose constructor bumps live and made; Lib.Box's methods take plain (borrowed) IEnumerable<int>
//!   formals. src is a named TSource kept alive by using var, so it is still live (1) when the totals
//!   print. Per iteration: a?.Take(src.Where(x > 1)) counts 2, 3, 4 = 3; b?.Take(...) is null: 1000;
//!   a?.Take(arr) = 4; b?.Take(arr): 1000; a?.Take(arr.Select(x * 2)) = 4. 3 + 1000 + 4 + 1000 + 4 = 2011
//!   per iteration, 201100 for 100. made = 1: the only TSource is src. The base failure is a segmentation
//!   fault inside the imported callee.
module Conf;
import Lib;

public class Program
  public static method Main()
    var n := 0;
    using var keep := new Box();
    using var src := new TSource();
    var arr: Array<int> := [1, 2, 3, 4];
    var a: Box? := keep;
    var b: Box? := null;
    for var i in 0 ..< 100 do
      var r1 := a?.Take(src.Where(lambda(x) => x > 1)) ?? 0;
      var r2 := b?.Take(src.Where(lambda(x) => x > 1)) ?? 1000;
      var r3 := a?.Take(arr) ?? 0;
      var r4 := b?.Take(arr) ?? 1000;
      var r5 := a?.Take(arr.Select(lambda(x) => x * 2)) ?? 0;
      n := n + r1 + r2 + r3 + r4 + r5;
    end for;
    Console.WriteLine(n.ToString());
    Console.WriteLine("live=" + TSource.live.ToString() + " made=" + TSource.made.ToString());
  end Main;
end Program;
