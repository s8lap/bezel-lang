//! case: s28_3_9_0142
//! doc: spec
//! section: 28.3.9
//! title: a Wait that completes settles the task
//! rule: a `Wait()` or a read of `Result` that completes
//! cites: 28.3.9, 28.3.1
//! expect: accept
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
    t.Wait();
    using var s := Domain.Spawn(Fns.Serve, move a);
    s.Wait();
  end Run;
end Program;
