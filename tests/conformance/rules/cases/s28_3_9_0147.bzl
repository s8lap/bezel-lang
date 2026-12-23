//! case: s28_3_9_0147
//! doc: spec
//! section: 28.3.9
//! title: a handler reached before the second await still has that task pending
//! rule: A `catch` or `finally` part is reached from each point of the protected body that can raise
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
    var d := new Conn("d");
    using var t := Fns.Show(a);
    using var u := Fns.Fail(d);
    try
      await u;
      await t;
    catch
      InvalidOperationException => Console.WriteLine("caught"),
    end try;
    using var s := Domain.Spawn(Fns.Serve, move a);
    await s;
  end Run;
end Program;
