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
  static async method Fail(q: Q): Task
    await Task.Delay(1);
    throw new InvalidOperationException("no");
  end Fail;
  public static async method Main(): Task
    var a := new Q();
    var d := new Q();
    using var t := Show(d);
    using var u := Fail(a);
    try
      await u;
      await t;
    catch
      InvalidOperationException => Console.WriteLine("caught"),
    end try;
    using var s := Domain.Spawn(W, move d);
    await s;
    await Task.Delay(60);
  end Main;
end Program;
