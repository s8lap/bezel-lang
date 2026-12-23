//! case: s28_3_9_0132
//! doc: spec
//! section: 28.3.9
//! title: a value lent to a task given to FireAndForget may not be transferred
//! rule: so does one moved to a callee, to a field or to `Task.FireAndForget`: it stays pending to the
//!   end of the body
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
    Task.FireAndForget(Fns.Show(a));
    using var s := Domain.Spawn(Fns.Serve, move a);
    await s;
  end Run;
end Program;
