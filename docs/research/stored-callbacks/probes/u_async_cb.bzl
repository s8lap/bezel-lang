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
public class Program
  public static async method Main(): Task
    using var h := new H();
    using var ev := new AsyncEventSource<int>();
    var b := h.F!;
    var t := ev.RaiseAsync(0);
    await t;
    do
      using var sub := ev.Subscribe(async lambda(x) => do await Task.Delay(20); Console.WriteLine($"h {b.N}"); end);
      await ev.RaiseAsync(1);
    end do;
    using var s := Domain.Spawn(W0.W, (move h.F)!);
    await s;
  end Main;
end Program;
