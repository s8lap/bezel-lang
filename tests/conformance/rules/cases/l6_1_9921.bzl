//! case: l6_1_9921
//! doc: stdlib
//! section: 6.1
//! title: ThrowIfCancellationRequested through a Token property works inside a generic method
//! rule: returns with no effect otherwise
//! cites: 6.1
//! expect: run
//! output: 5
//! issue: 10911
module Conf;

import System.Threading;

public class C
  public static method G<T>(x: T): T
    using var cts := new CancellationTokenSource();
    cts.Token.ThrowIfCancellationRequested();
    return x;
  end G;
end C;

public class Program
  public static method Main(): int
    Console.WriteLine(C.G<int>(5));
    return 0;
  end Main;
end Program;
