//! case: s28_3_9_0158
//! doc: spec
//! section: 28.3.9
//! title: a TaskScope child holds the value a captured borrow refers to until Join
//! rule: Where its bounding object is a `using var` or `await using var` local, it settles when that
//!   local's scope ends, and in a `TaskScope` also at a completed `Join()`
//! cites: 28.3.9, 28.3.1
//! expect: reject
//! diagnostic: `h.F`
//! issue: 11182
module Conf;

import System.Threading;

public sealed class Box
  public owned F: Conn? := new Conn("f");
end Box;

public sealed class Conn(name: string)
  public property Name: string => name;
end Conn;

public class Fns
  public static method Serve(owned c: Conn) => c.Dispose();
  public static async method Show(c: Conn): Task
    await Task.Delay(5);
    Console.WriteLine(c.Name);
  end Show;
  public static async method Fail(c: Conn): Task
    await Task.Delay(1);
    throw new InvalidOperationException(c.Name);
  end Fail;
end Fns;

public class Program
  public static async method Run(flag: bool): Task
    using var h := new Box();
    var b := h.F!;
    await using var scope := new TaskScope();
    scope.Spawn(lambda() => Fns.Show(b));
    using var s := Domain.Spawn(Fns.Serve, (move h.F)!);
    await scope.Join();
    await s;
  end Run;
end Program;
