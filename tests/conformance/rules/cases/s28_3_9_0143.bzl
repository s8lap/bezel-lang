//! case: s28_3_9_0143
//! doc: spec
//! section: 28.3.9
//! title: tasks handed over in a collection are pending until its WhenAll settles
//! rule: an owned collection of them that the call hands over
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
    using var s := Domain.Spawn(Fns.Serve, move a);
    await Task.WhenAll(move ts);
    await s;
  end Run;
end Program;
