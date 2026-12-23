//! case: s28_3_9_0138
//! doc: spec
//! section: 28.3.9
//! title: WhenAll over a moved collection settles every task added to it
//! rule: either of these on an aggregate made by `Task.WhenAll`, for every task given to it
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
    var pending := new OwningArray<Task>();
    for var i in 0..<3 do
      pending.Add(Fns.Show(a));
    end for;
    await Task.WhenAll(move pending);
    using var s := Domain.Spawn(Fns.Serve, move a);
    await s;
  end Run;
end Program;
