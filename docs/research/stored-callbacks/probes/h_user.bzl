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
public class Keep
  private scoped _cb: (int) -> ();
  public constructor(scoped cb: (int) -> ()) _cb := cb; end constructor;
  public method Fire() => _cb(1);
end Keep;
public class Program
  static method W(owned q: Q)
    Console.WriteLine($"W got {q.N}");
    q.N := 99;
    using var c := move q; var x := 0; while x < 60000000 do x := x + 1; end;
  end W;
  static async method Show(q: Q): Task
    await Task.Delay(20);
    Console.WriteLine($"show {q.N}");
  end Show;
  public static async method Main(): Task
    using var h := new H();
    var b := h.F!;
    using var sub := new Keep(lambda(x) => Console.WriteLine($"handler {b.N}"));
    using var s := Domain.Spawn(W, (move h.F)!);
    await Task.Delay(20);
    sub.Fire();
    await s;
  end Main;
end Program;
