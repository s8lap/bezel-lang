//! case: s28_3_9_0150
//! doc: spec
//! section: 28.3.9
//! title: a store into an owning collection of the same domain is a transfer too
//! rule: At rows K3.1–K3.4, K3.7 and K3.12 of the consume table a pending task counts as a live local
//!   borrow of every source it holds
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
    using var keep := new OwningArray<Conn>();
    using var t := Fns.Show(a);
    keep.Add(move a);
    await t;
  end Run;
end Program;
