//! case: s28_3_9_0161
//! doc: spec
//! section: 28.3.9
//! title: a task that failed to be awaited a second time is not known to have settled
//! rule: for an `OwningTask<T>` that was lent to a call, captured by a closure or stored as a borrow
//!   before, only one that completes, since a second `await` raises
//! cites: 28.3.9, 28.3.1
//! expect: reject
//! diagnostic: `a`
//! issue: 11182
module Conf;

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
  public static async method Copy(c: Conn): OwningTask<Conn>
    await Task.Delay(1);
    return new Conn(c.Name);
  end Copy;
  public static method Peek(t: OwningTask<Conn>) => Console.WriteLine(t.IsCompleted);
end Fns;

public class Program
  public static async method Run(flag: bool): Task
    var a := new Conn("a");
    using var t := Fns.Copy(a);
    Fns.Peek(t);
    try
      using var r := await t;
      Console.WriteLine(r.Name);
    catch
      InvalidOperationException => Console.WriteLine("raised"),
    end try;
    using var s := Domain.Spawn(Fns.Serve, move a);
    await s;
  end Run;
end Program;
