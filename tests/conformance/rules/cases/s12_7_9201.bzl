//! case: s12_7_9201
//! doc: spec
//! section: 12.7
//! title: a null Object is not an instance of Range<int>
//! rule: `is T` tests whether a value is an instance of `T` and produces `bool`
//! cites: 12.7, 19.5
//! expect: run
//! output: False
//! issue: 10794
//! notes: Harvested from the #10794 review (rev-m104c, control null_carrier_is_not_a_range,
//!   base-green). A null reference is an instance of no type (§19.5). Trace: n is null, so `n is
//!   Range<int>` is False.
module Conf;

public class Program
  public static method Main()
    var n: Object := null;
    Console.WriteLine(n is Range<int>);
  end Main;
end Program;
