// A class keeps a CancellationToken it was given.
module M;
import System;
import System.Threading;
class Worker
  private _ct: CancellationToken;
  public constructor(ct: CancellationToken) _ct := ct; end constructor;
  public method Stop(): bool => _ct.IsCancellationRequested;
end Worker;
class Program
  public static method Main(): int
    using var s := new CancellationTokenSource();
    using var w := new Worker(s.Token);
    s.Cancel();
    Console.WriteLine(w.Stop());
    return 0;
  end Main;
end Program;
