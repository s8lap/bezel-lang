//! case: s28_3_11_9302
//! doc: spec
//! section: 28.3.11
//! title: nested ?. calls with null and non-null receivers evaluate and dispose exactly the arguments that run
//! rule: and a temporary whose producing subexpression never ran was never produced
//! cites: 7.5, 28.3.11, 29.11
//! expect: run
//! output: 11900
//!   live=0 made=300
//! notes: Harvested from the #9856 review (r43-rev-c279-9856, probe p3_nested). TSource is an imported user
//!   IEnumerable<int> class whose destructor decrements TSource.live and whose constructor bumps live and
//!   made; Lib.Box's methods take plain (borrowed) IEnumerable<int> formals. a and c are non-null, b is
//!   null. Per iteration: a?.Mix(b?.Take(new TSource()) ?? 7, new TSource()) skips the inner call (b
//!   null, 7) and makes one source: 7 + 4 = 11. a?.Mix(c?.Take(new TSource()) ?? 7, new TSource()) makes
//!   two sources: 4 + 4 = 8. b?.Mix(...) is null and evaluates nothing: 100. Per iteration 119 and 3
//!   sources; 100 iterations give 11900, made = 300, live = 0. The base failure is a segmentation fault
//!   inside the imported callee.
module Conf;
import Lib;

public class Program
  public static method Main()
    var total := 0;
    using var ka := new Box();
    using var kc := new Box();
    var a: Box? := ka;
    var b: Box? := null;
    var c: Box? := kc;
    for var i in 0 ..< 100 do
      var r1 := a?.Mix(b?.Take(new TSource()) ?? 7, new TSource()) ?? 100;
      var r2 := a?.Mix(c?.Take(new TSource()) ?? 7, new TSource()) ?? 100;
      var r3 := b?.Mix(c?.Take(new TSource()) ?? 7, new TSource()) ?? 100;
      total := total + r1 + r2 + r3;
    end for;
    Console.WriteLine(total.ToString());
    Console.WriteLine("live=" + TSource.live.ToString() + " made=" + TSource.made.ToString());
  end Main;
end Program;
