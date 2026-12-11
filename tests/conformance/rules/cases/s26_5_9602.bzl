//! case: s26_5_9602
//! doc: spec
//! section: 26.5
//! title: an extension block whose where clause INumber<long> applies to Array<long>
//! rule: A `where` clause is an *applicability* filter, never a ranking signal.
//! cites: 26.5.1, 26.4, 14.2
//! expect: run
//! stdout: 1
//! notes: Harvested from rev-m98 (#10564). Admitting twin of the INumber<long> extension-filter
//!   reject case.
module Conf;
// trace: x.F() on Array<long>: T := long, long conforms to INumber<long>, so the filter is
//   satisfied and the block applies; F returns 1, prints 1.
public extension IEnumerable<T> where T: INumber<long>
  public method F(): int
    return 1;
  end F;
end extension;
public class Program
  public static method Main()
    var x: Array<long> := [1L, 2L, 3L];
    Console.WriteLine(x.F());
  end Main;
end Program;
