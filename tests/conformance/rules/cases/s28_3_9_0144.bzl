//! case: s28_3_9_0144
//! doc: spec
//! section: 28.3.9
//! title: WhenAll settles the tasks of a collection a call handed over
//! rule: by being in the collection when a call handed it over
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
  public static method StartAll(c: Conn): owned OwningArray<Task>
    var r := new OwningArray<Task>();
    r.Add(Show(c));
    return r;
  end StartAll;
end Fns;

public class Program
  public static async method Run(flag: bool): Task
    var a := new Conn("a");
    var ts := Fns.StartAll(a);
    await Task.WhenAll(move ts);
    using var s := Domain.Spawn(Fns.Serve, move a);
    await s;
  end Run;
end Program;
