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
public class Pub
  public owned Ev: EventSource<int> := new EventSource<int>();
end Pub;
public class Reader
  private _q: Q;
  public constructor(scoped q: Q) _q := q; end constructor;
  public method Next(): int => _q.N;
end Reader;
public class W0
  public static method W(owned q: Q)
    q.N := 99;
    using var c := move q; var x := 0; while x < 60000000 do x := x + 1; end;
  end W;
end W0;
public class Own
  private owned _f: Q? := new Q(7);
  private owned readonly _ev: EventSource<int> := new();
  public property Cur: Q => _f!;
  public constructor()
    var b := Cur;
    _ev += lambda(x) => Console.WriteLine($"handler {b.N}");
  end constructor;
  public method Send() => Task.FireAndForget(Domain.Spawn(W0.W, (move _f)!));
  public method Fire() => _ev.Raise(1);
end Own;
public class Program
  public static async method Main(): Task
    using var h := new H();
    using var o := new Own();
    o.Send();
    await Task.Delay(20);
    o.Fire();
    await Task.Delay(200);
  end Main;
end Program;
