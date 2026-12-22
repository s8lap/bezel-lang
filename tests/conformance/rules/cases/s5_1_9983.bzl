//! case: s5_1_9983
//! doc: spec
//! section: 5.1
//! title: a constant too large for the element type of a target-typed Atomic is rejected
//! rule: A constant whose value does not fit the target's range is a compile error at the
//!   conversion site — never a silent truncation.
//! cites: 5.1
//! expect: reject
//! diagnostic: does not fit
//! notes: stdlib §6.4. rv-10914 probe tt_long (#10916).
module Conf;
import System;
import System.Threading;
public class Program
  public static method Main(): int
    using var a: Atomic<int> := new(5000000000L);
    Console.WriteLine(a.Value);
    return 0;
  end Main;
end Program;
