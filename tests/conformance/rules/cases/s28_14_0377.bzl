//! case: s28_14_0377
//! doc: spec
//! section: 28.14
//! title: a `using var` over a borrow bounds no scoped borrow
//! rule: Neither a capture-bearing callback nor a borrow is admitted under it
//! cites: 28.14, 28.10
//! expect: reject
//! diagnostic: bounding object
//! issue: 11189
module Conf;

public sealed class Conn(name: string)
  public property Name: string => name;
  public method On(x: int) => Console.WriteLine($"{name} {x}");
end Conn;

public sealed class Box
  public owned F: Conn? := new Conn("f");
end Box;

public class Pub
  public owned Ev: EventSource<int> := new EventSource<int>();
end Pub;

public class Reader
  private _c: Conn;
  public constructor(scoped c: Conn)
    _c := c;
  end constructor;
  public method Next(): string => _c.Name;
end Reader;

public class Fns
  public static method Serve(owned c: Conn) => c.Dispose();
  public static async method Show(c: Conn): Task
    await Task.Delay(5);
    Console.WriteLine(c.Name);
  end Show;
end Fns;

public class Keeper
  private _c: Conn? := null;
  public method Keep(scoped c: Conn)
    _c := c;
  end Keep;
  public method Name(): string => _c?.Name ?? "none";
end Keeper;

public class Program
  public static method Run(kp: Keeper)
    using var q := new Conn("q");
    using var k := kp;
    k.Keep(scoped q);
  end Run;
end Program;
