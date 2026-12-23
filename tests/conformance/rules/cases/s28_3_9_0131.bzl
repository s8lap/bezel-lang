//! case: s28_3_9_0131
//! doc: spec
//! section: 28.3.9
//! title: an unbound awaited call leaves nothing pending
//! rule: An unbound `await Show(a);` leaves nothing pending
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
  public static async method Run(flag: bool): Task
    var a := new Conn("a");
    await Fns.Show(a);
    using var s := Domain.Spawn(Fns.Serve, move a);
    await s;
  end Run;
end Program;
