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
  static method StartAll(q: Q): owned OwningArray<Task>
    var r := new OwningArray<Task>();
    r.Add(Show(q));
    return r;
  end StartAll;
  public static async method Main(): Task
    var a := new Q(1);
    var ts := StartAll(a);
    using var s := Domain.Spawn(W, move a);
    await Task.WhenAll(move ts);
    await s;
  end Main;
end Program;
