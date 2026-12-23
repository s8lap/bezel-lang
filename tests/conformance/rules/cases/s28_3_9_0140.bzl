//! case: s28_3_9_0140
//! doc: spec
//! section: 28.3.9
//! title: a task over a lambda holds each value its captured variable is given
//! rule: A task whose frame captures a variable, directly or through a function value, holds every value
//!   that the variable is given until the task settles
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
end Fns;

public class Program
  public static async method Run(flag: bool): Task
    var a := new Conn("a");
    var f := async lambda() => do
      await Task.Delay(5);
      Console.WriteLine(a.Name);
    end;
    using var t := f();
    a := new Conn("b");
    using var s := Domain.Spawn(Fns.Serve, move a);
    await t;
    await s;
  end Run;
end Program;
