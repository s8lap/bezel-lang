//! case: s28_14_0375
//! doc: spec
//! section: 28.14
//! title: a capture-free handler needs no bound, so a `using var` over a borrow may head its call
//! rule: capture-free callbacks are always admitted
//! cites: 28.14, 28.10
//! expect: accept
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

public class Program
  public static method Run(p: Pub)
    using var ev := p.Ev;
    ev.Add(lambda(x) => Console.WriteLine(x));
  end Run;
end Program;
