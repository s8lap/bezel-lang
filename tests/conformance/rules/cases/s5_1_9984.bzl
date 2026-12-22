//! case: s5_1_9984
//! doc: spec
//! section: 5.1
//! title: a too-large constant in an owned Atomic field initializer is rejected
//! rule: A constant whose value does not fit the target's range is a compile error at the
//!   conversion site — never a silent truncation.
//! cites: 5.1
//! expect: reject
//! diagnostic: does not fit
//! notes: stdlib §6.4. rv-10914 probe tt_field (#10916).
module Conf;
import System;
import System.Threading;
class H
  private owned _a: Atomic<int> := new(5000000000L);
  public constructor() end constructor;
  public method V(): int => _a.Value;
end H;
public class Program
  public static method Main(): int
    using var h := new H();
    Console.WriteLine(h.V());
    return 0;
  end Main;
end Program;
