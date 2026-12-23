//! case: s28_3_9_0166
//! doc: spec
//! section: 28.3.9
//! title: an explicit disposal of the subscription does not release the value
//! rule: Where its bounding object is a `using var` or `await using var` local, it settles when that
//!   local's scope ends
//! cites: 28.3.9, 28.14
//! expect: reject
//! diagnostic: `h.F`
//! issue: 11184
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

public class Program
  public static async method Run(flag: bool): Task
    using var h := new Box();
    var b := h.F!;
    using var ev := new EventSource<int>();
    using var sub := ev.Subscribe(lambda(x) => Console.WriteLine(b.Name));
    sub.Dispose();
    using var s := Domain.Spawn(Fns.Serve, (move h.F)!);
    await s;
  end Run;
end Program;
