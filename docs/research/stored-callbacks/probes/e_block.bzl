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
    using var ev := new EventSource<int>();
    var b := h.F!;
    do
      using var sub := ev.Subscribe(lambda(x) => Console.WriteLine($"handler {b.N}"));
      ev.Raise(0);
    end do;
    using var s := Domain.Spawn(W, (move h.F)!);
    await Task.Delay(20);
    await s;
  end Main;
end Program;
