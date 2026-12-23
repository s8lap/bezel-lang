//! case: s28_3_9_0162
//! doc: spec
//! section: 28.3.9
//! title: under the report mode, a transfer out of an object lent to a running task reports
//! rule: a transfer of `move h.F` is not rejected, since only the callee shows whether its task uses the
//!   value of `h.F`. The trust-admission report names such a transfer
//! cites: 28.3.9, 28.3.12
//! expect: warn
//! flags: --report-trust-admissions
//! diagnostic: trust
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
  public static async method ShowBox(h: Box): Task
    var b := h.F!;
    await Task.Delay(5);
    Console.WriteLine(b.Name);
  end ShowBox;
end Fns;

public class Program
  public static async method Run(flag: bool): Task
    using var h := new Box();
    using var t := Fns.ShowBox(h);
    using var s := Domain.Spawn(Fns.Serve, (move h.F)!);
    await t;
    await s;
  end Run;
end Program;
