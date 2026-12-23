module P;
import System;
import System.Threading;
public sealed class Q
  public N: int := 1;
  public constructor(n: int)
    N := n;
  end constructor;
  destructor Console.WriteLine($"Q{N} disposed"); N := -N; end destructor;
end Q;
public sealed class H
  public owned F: Q? := new Q(7);
end H;
public class Hub
  private owned _f: Q? := new Q(7);
  private owned readonly _ev: EventSource<int> := new();
  static method W(owned q: Q)
    q.N := 99;
    using var c := move q; var x := 0; while x < 60000000 do x := x + 1; end;
  end W;
  public async method Go(): Task
    var b := _f!;
    _ev += lambda(x) => Console.WriteLine($"handler {b.N}");
    using var s := Domain.Spawn(W, (move _f)!);
    await Task.Delay(20);
    _ev.Raise(1);
    await s;
  end Go;
end Hub;
public class Program
  public static async method Main(): Task
    using var h := new Hub();
    await h.Go();
  end Main;
end Program;
