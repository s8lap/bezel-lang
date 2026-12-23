//! case: s28_3_9_0160
//! doc: spec
//! section: 28.3.9
//! title: a store into an owned field of a local is admitted under a pending task
//! rule: a store into an owned field that What a field path freezes above does not freeze
//! cites: 28.3.9, 28.3.1
//! expect: accept
//! issue: 11182
module Conf;

public sealed class Box
  public owned F: Conn? := new Conn("f");
end Box;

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
    using var h := new Box();
    using var t := Fns.Show(a);
    h.F := a;
    await t;
  end Run;
end Program;
