// f7 by the source-field remedy: the class owns a source linked to the token it was given.
module M;
import System;
import System.Threading;
class Worker
  private owned _src: CancellationTokenSource;
  public constructor(ct: CancellationToken) _src := CancellationTokenSource.CreateLinked(ct, CancellationToken.None); end constructor;
  public method Stop(): bool => _src.Token.IsCancellationRequested;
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
