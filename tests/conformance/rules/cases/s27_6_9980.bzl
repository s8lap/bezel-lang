//! case: s27_6_9980
//! doc: spec
//! section: 27.6
//! title: a bound reference to Cancel of a CancellationTokenSource assigned to a local cancels it
//! rule: Method references work for static methods, instance methods (the instance is captured at
//!   formation
//! cites: 27.6
//! expect: run
//! output: True
//! issue: 10910
//! notes: The assignment form, where the current defect drops the store and keeps the earlier
//!   lambda.
module Conf;

import System.Threading;

public class Program
  public static method Main(): int
    using var cts := new CancellationTokenSource();
    var f: () -> () := lambda() => Console.WriteLine("old");
    f := cts.Cancel;
    f();
    Console.WriteLine(cts.Token.IsCancellationRequested);
    return 0;
  end Main;
end Program;
