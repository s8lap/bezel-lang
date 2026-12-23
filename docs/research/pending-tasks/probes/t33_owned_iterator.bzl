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
  static method Each(q: Q): IEnumerator<int>
    yield return q.N;
    yield return q.N;
  end Each;
  static async method Drain(owned it: IEnumerator<int>): Task
    while it.MoveNext() do
      Console.WriteLine($"drain {it.Current}");
      await Task.Delay(20);
    end while;
  end Drain;
  public static async method Main(): Task
    var a := new Q(1);
    using var t := Drain(Each(a));
    using var s := Domain.Spawn(W, move a);
    await t;
    await s;
  end Main;
end Program;
