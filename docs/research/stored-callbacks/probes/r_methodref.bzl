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
public sealed class L
  public N: int := 7;
  public method On(x: int) => Console.WriteLine($"on {N}");
end L;
public sealed class HL
  public owned F: L? := new L();
end HL;
public class WL
  public static method W(owned q: L) 
    q.N := 99;
    using var c := move q; var x := 0; while x < 60000000 do x := x + 1; end;
  end W;
end WL;
public class Program
  public static async method Main(): Task
    using var h := new H();
    using var g := new HL();
    using var ev := new EventSource<int>();
    using var sub := ev.Subscribe(g.F!.On);
    using var s := Domain.Spawn(WL.W, (move g.F)!);
    await Task.Delay(20);
    ev.Raise(1);
    await s;
  end Main;
end Program;
