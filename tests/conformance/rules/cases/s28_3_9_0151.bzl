//! case: s28_3_9_0151
//! doc: spec
//! section: 28.3.9
//! title: storing the value first and starting the task from its holder is admitted
//! rule: store it first and start the task from the holder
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
    using var keep := new OwningArray<Conn>();
    keep.Add(move a);
    using var t := Fns.Show(keep[keep.Count - 1]);
    await t;
  end Run;
end Program;
