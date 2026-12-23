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
    using var keep := new OwningArray<Q>();
    var a := new Q();
    using var t := Show(a);
    keep.Add(move a);
    await t;
  end Main;
end Program;
