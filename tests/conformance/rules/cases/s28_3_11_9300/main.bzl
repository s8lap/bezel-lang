//! case: s28_3_11_9300
//! doc: spec
//! section: 28.3.11
//! title: a fresh imported source in a ?. call is produced and disposed only on non-null iterations
//! rule: and a temporary whose producing subexpression never ran was never produced
//! cites: 7.5, 28.3.11, 29.11
//! expect: run
//! output: 10400
//!   live=0 made=100
//! notes: Harvested from the #9856 review (r43-rev-c279-9856, probe p1_alternate). TSource is an imported user
//!   IEnumerable<int> class whose destructor decrements TSource.live and whose constructor bumps live and
//!   made; Lib.Box's methods take plain (borrowed) IEnumerable<int> formals. Every even iteration has a
//!   null receiver, so by 7.5 the argument new TSource() is not evaluated and nothing is produced or
//!   disposed; every odd iteration produces one source and disposes it at the end of the full expression.
//!   Even: 100 x 100 = 10000. Odd: 100 x Count() = 100 x 4 = 400. made = 100 and live = 0. The base
//!   failure is a segmentation fault inside the imported callee.
module Conf;
import Lib;

public class Program
  public static method Main()
    var total := 0;
    using var keep := new Box();
    var r: Box? := null;
    for var i in 0 ..< 200 do
      if i mod 2 = 0 then
        r := null;
      else
        r := keep;
      end if;
      total := total + (r?.Take(new TSource()) ?? 100);
    end for;
    Console.WriteLine(total.ToString());
    Console.WriteLine("live=" + TSource.live.ToString() + " made=" + TSource.made.ToString());
  end Main;
end Program;
