//! case: l5_1_9697
//! doc: stdlib
//! section: 5.1
//! title: Sum() over long and decimal sequences stays long and decimal on lazy and IEnumerable receivers
//! rule: public method Sum(): owned T;
//! cites: 5.1, 2.19
//! expect: run
//! output: 9000000000
//!   3.75
//!   9000000000
//!   3.75
//! issue: 9796
//! notes: Harvested from the #9796 review (r43-rev-c233-9796, probe p6_prims, trimmed). Control for the record
//!   typing: the primitive element types keep their own sum type and value on both receivers (a long sum
//!   is not narrowed to int, a decimal sum keeps its fraction). Trace: 3000000000 + 6000000000 =
//!   9000000000; 1.5m + 2.25m = 3.75m, rendered 3.75 (stdlib 9.3, no trailing zeros).
module Conf;

public class Program
  public static method Main()
    var l := new Array<long>();
    l.Add(3000000000L);
    l.Add(6000000000L);
    var m := new Array<decimal>();
    m.Add(1.5m);
    m.Add(2.25m);
    var el: IEnumerable<long> := l;
    var em: IEnumerable<decimal> := m;
    Console.WriteLine(l.Where(lambda(x) => true).Sum());
    Console.WriteLine(m.Where(lambda(x) => true).Sum());
    Console.WriteLine(el.Sum());
    Console.WriteLine(em.Sum());
  end Main;
end Program;
