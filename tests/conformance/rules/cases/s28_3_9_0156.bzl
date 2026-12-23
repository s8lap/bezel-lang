//! case: s28_3_9_0156
//! doc: spec
//! section: 28.3.9
//! title: a WhenEach loop that runs to its end settles every task given to it
//! rule: an `await for` over `Task.WhenEach` that ends without `break`, `return` or an exception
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
    using var u := Fns.Show(a);
    var both: Array<Task> := [t, u];
    await for var done in Task.WhenEach(both) do
      Console.WriteLine(done.IsFaulted);
    end for;
    using var s := Domain.Spawn(Fns.Serve, move a);
    await s;
  end Run;
end Program;
