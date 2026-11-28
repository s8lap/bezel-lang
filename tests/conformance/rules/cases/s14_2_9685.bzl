//! case: s14_2_9685
//! doc: spec
//! section: 14.2
//! title: Sum() over an IEnumerable<T> and a lazy Where of an Array<T> under where T: INumber<T> is admitted
//! rule: whose constraints guarantee conformance to I
//! cites: 5.1, 2.19
//! expect: run
//! output: 6
//!   6
//! issue: 9561
//! notes: Harvested from the #9561 review (r43-rev-c219-9561, probe single/sum_generic_ok). Admitting twin of
//!   s14_2_9684: the `where T: INumber<T>` bound guarantees conformance (rule 6), so Sum() on the plain
//!   IEnumerable<T> and on a lazy Where over an Array<T> is admitted. Sum of 1+2+3 is 6 on both.
module Conf;

public class Program
  static method N<T>(a: IEnumerable<T>): T where T: INumber<T> => a.Sum();

  static method W<T>(a: Array<T>): T where T: INumber<T> => a.Where(lambda(x) => true).Sum();

  public static method Main()
    var ii := new Array<int>();
    ii.Add(1); ii.Add(2); ii.Add(3);
    Console.WriteLine(N<int>(ii));
    Console.WriteLine(W<int>(ii));
  end Main;
end Program;
