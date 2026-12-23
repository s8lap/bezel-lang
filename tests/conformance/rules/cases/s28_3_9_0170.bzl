//! case: s28_3_9_0170
//! doc: spec
//! section: 28.3.9
//! title: a value a stored callback holds is not returned under an owned return
//! rule: A value given to a `scoped` parameter counts as a task started over what it holds: a callback's
//!   captures, a method reference's receiver, or the borrow itself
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
  public static method Run(h: Box, ev: EventSource<int>): owned Conn
    var b := h.F!;
    using var sub := ev.Subscribe(lambda(x) => Console.WriteLine(b.Name));
    ev.Raise(1);
    return (move h.F)!;
  end Run;
end Program;
