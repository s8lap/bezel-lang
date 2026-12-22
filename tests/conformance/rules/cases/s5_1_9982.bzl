//! case: s5_1_9982
//! doc: spec
//! section: 5.1
//! title: an int variable widens to the long element of an Atomic constructor
//! rule: | `int` | `long`, `float`, `double`, `decimal` |
//! cites: 5.1
//! expect: run
//! output: -7
//! notes: stdlib §6.4. r49-10914 candidate atomic_widening (#10916).
module Conf;
import System;
import System.Threading;
public class Program
  public static method Main(): int
    var i := -7;
    using var a := new Atomic<long>(i);
    Console.WriteLine(a.Value);
    return 0;
  end Main;
end Program;
