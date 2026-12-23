//! case: s28_3_9_0146
//! doc: spec
//! section: 28.3.9
//! title: two tasks over two values settle separately
//! rule: an `await` of the task, or of a local whose one source is the task's local, that completes or
//!   raises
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
    var d := new Conn("d");
    using var t := Fns.Show(a);
    using var u := Fns.Show(d);
    await t;
    using var s := Domain.Spawn(Fns.Serve, move a);
    await u;
    await s;
  end Run;
end Program;
