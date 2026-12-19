//! case: s12_7_9202
//! doc: spec
//! section: 12.7
//! title: a boxed Range<long> is not an instance of Range<int>
//! rule: `is T` tests whether a value is an instance of `T` and produces `bool`
//! cites: 12.7, 14.1, 9.8
//! expect: run
//! output: False
//! issue: 10794
//! notes: Harvested from the #10794 review (rev-m104c, control range_int_is_not_range_long,
//!   base-green). Range<int> and Range<long> are different instantiations (§14.1), so a boxed
//!   Range<long> is an instance of Range<long> only. Trace: `o is Range<int>` is False.
module Conf;

public class Program
  public static method Main()
    var o: Object := 1L..4L;
    Console.WriteLine(o is Range<int>);
  end Main;
end Program;
