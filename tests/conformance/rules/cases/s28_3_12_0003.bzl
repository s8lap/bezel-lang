//! case: s28_3_12_0003
//! doc: spec
//! section: 28.3.12
//! title: under the report mode, a stored lambda that returns a task over a borrow reports
//! rule: a callback that returns a `Task`-family value and whose captures carry a borrow source, admitted at
//!   a `scoped` position, is such a frame's site
//! cites: 28.3.12, 28.14
//! expect: warn
//! flags: --report-trust-admissions
//! diagnostic: trust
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
    using var ev := new AsyncEventSource<int>();
    using var sub := ev.Subscribe(lambda(x) => Fns.Show(b));
    await ev.RaiseAsync(1);
  end Run;
end Program;
