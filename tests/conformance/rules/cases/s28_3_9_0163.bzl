//! case: s28_3_9_0163
//! doc: spec
//! section: 28.3.9
//! title: a value a running task holds may not be moved into an `out owned` parameter
//! rule: a `move` into a local that is not a `ref` or `out` parameter
//! cites: 28.3.9, 22.3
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
  public static method Open(out owned c: Conn)
    var a := new Conn("a");
    Task.FireAndForget(Show(a));
    c := move a;
  end Open;
end Fns;
