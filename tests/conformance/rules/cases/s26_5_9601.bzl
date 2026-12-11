//! case: s26_5_9601
//! doc: spec
//! section: 26.5
//! title: an extension block whose where clause INumber<long> does not apply to Array<int>
//! rule: A `where` clause is an *applicability* filter, never a ranking signal.
//! cites: 26.5.1, 26.4, 14.2
//! expect: reject
//! diagnostic: no member
//! notes: Harvested from rev-m98 (#10564, 10564_reject_extension_filter_named). Candidate's
//!   INumber<TimeSpan> replaced by INumber<long> to keep the head well-formed. Admitting twin
//!   is the next case.
module Conf;
// trace: x.F() on Array<int>: no instance member F; the extension block head IEnumerable<T> is
//   receiver-driven, T := int. The block-level where T: INumber<long> is an applicability
//   filter; int does not conform to INumber<long>, so the block does not apply and nothing
//   supplies F: a compile error at the name (section 26.5 rule 2).
public extension IEnumerable<T> where T: INumber<long>
  public method F(): int
    return 1;
  end F;
end extension;
public class Program
  public static method Main()
    var x: Array<int> := [1, 2, 3];
    Console.WriteLine(x.F());
  end Main;
end Program;
