//! case: s28_3_9_0141
//! doc: spec
//! section: 28.3.9
//! title: a Wait that raises does not settle the task
//! rule: a `Wait()` or a read of `Result` that completes, since inside a domain both can raise while the task still runs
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
  public static method Run(owned a: Conn)
    using var t := Fns.Show(a);
    try
      t.Wait();
    catch
      InvalidOperationException => Console.WriteLine("raised"),
    end try;
    using var s := Domain.Spawn(Fns.Serve, move a);
  end Run;
end Program;
