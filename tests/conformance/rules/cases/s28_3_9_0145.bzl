//! case: s28_3_9_0145
//! doc: spec
//! section: 28.3.9
//! title: a task holds what an iterator frame given to it carries
//! rule: the sources of each frame that is the receiver or an argument, an `owned` one included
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
  public static method Each(c: Conn): IEnumerator<int>
    yield return c.Name.Length;
    yield return c.Name.Length;
  end Each;
  public static async method Drain(owned it: IEnumerator<int>): Task
    while it.MoveNext() do
      await Task.Delay(1);
    end while;
  end Drain;
end Fns;

public class Program
  public static async method Run(flag: bool): Task
    var a := new Conn("a");
    using var t := Fns.Drain(Fns.Each(a));
    using var s := Domain.Spawn(Fns.Serve, move a);
    await t;
    await s;
  end Run;
end Program;
