module P;
import System;
import System.Threading;
public sealed class Q
  public N: int := 1;
  destructor Console.WriteLine("Q disposed"); end destructor;
end Q;
public class Program
  static method W(owned q: Q) end W;
  static async method Show(q: Q): Task
    await Task.Delay(20);
    Console.WriteLine(q.N);
  end Show;
  public static async method Main(): Task
    var a := new Q();
    var pending := new OwningArray<Task>();
    for var i in 0..<3 do
      pending.Add(Show(a));
    end for;
    await Task.WhenAll(move pending);
    using var s := Domain.Spawn(W, move a);
    await s;
  end Main;
end Program;
