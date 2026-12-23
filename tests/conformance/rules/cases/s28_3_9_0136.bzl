//! case: s28_3_9_0136
//! doc: spec
//! section: 28.3.9
//! title: a move into a local is admitted under a pending task, and onward after it settles
//! rule: Two positions are excepted, whatever the source: a `move` into a local that is not a `ref`
//!   or `out` parameter, and a store into an owned field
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
    using var t := Fns.Show(a);
    var c := move a;
    await t;
    using var s := Domain.Spawn(Fns.Serve, move c);
    await s;
  end Run;
end Program;
