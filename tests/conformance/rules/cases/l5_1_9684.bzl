//! case: l5_1_9684
//! doc: stdlib
//! section: 5.1
//! title: Sum() over a lazy Where, an IEnumerable and a Select of numeric element types is admitted
//! rule: public extension IEnumerable<T> where T: INumber<T>
//! cites: 5.1, 2.19
//! expect: run
//! output: 5
//!   2.5
//!   3
//!   12
//! issue: 9561
//! notes: Harvested from the #9561 review (r43-rev-c219-9561, probe a_sum_admit, rewritten smaller). Admitting
//!   twin of l5_1_9680..l5_1_9683, l2_19_9680 and l2_19_9681: the numeric tower conforms to INumber<T>,
//!   so Sum() is admitted on every lazy receiver. Trace: [1,2,3] Where x>1 is 2+3 = 5; [1.5,2.5] Where
//!   x>2.0 is 2.5; IEnumerable<int> Where x<3 is 1+2 = 3; Select x*2 over [1,2,3] is 2+4+6 = 12. A double
//!   renders in its shortest round-trip form (stdlib 2.18), 2.5.
module Conf;

public class Program
  public static method Main()
    var a := new Array<int>();
    a.Add(1); a.Add(2); a.Add(3);
    var d := new Array<double>();
    d.Add(1.5); d.Add(2.5);
    var e: IEnumerable<int> := a;
    Console.WriteLine(a.Where(lambda(x) => x > 1).Sum());
    Console.WriteLine(d.Where(lambda(x) => x > 2.0).Sum());
    Console.WriteLine(e.Where(lambda(x) => x < 3).Sum());
    Console.WriteLine(a.Select(lambda(x) => x * 2).Sum());
  end Main;
end Program;
