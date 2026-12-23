//! case: s28_3_9_0155
//! doc: spec
//! section: 28.3.9
//! title: a loop that awaits each element settles nothing
//! rule: a loop that awaits a collection's elements and a test of `IsCompleted` settle nothing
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
end Fns;

public class Program
  public static async method Run(flag: bool): Task
    var a := new Conn("a");
    using var pending := new OwningArray<Task>();
    pending.Add(Fns.Show(a));
    for var t in pending do
      await t;
    end for;
    using var s := Domain.Spawn(Fns.Serve, move a);
    await s;
  end Run;
end Program;
