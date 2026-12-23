//! case: s28_3_9_0149
//! doc: spec
//! section: 28.3.9
//! title: an async body may not return a value that a task it started still holds
//! rule: At rows K3.1–K3.4, K3.7 and K3.12 of the consume table a pending task counts as a live local
//!   borrow of every source it holds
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
  public static async method Run(): OwningTask<Conn>
    var a := new Conn("a");
    Task.FireAndForget(Fns.Show(a));
    return a;
  end Run;
end Program;
