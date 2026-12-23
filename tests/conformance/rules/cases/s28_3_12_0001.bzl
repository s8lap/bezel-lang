//! case: s28_3_12_0001
//! doc: spec
//! section: 28.3.12
//! title: under the report mode, a handler stored by `this` over a borrow of a field reports
//! rule: the storage-held clause (a value given to a `scoped` parameter whose bounding object is `this`,
//!   where it holds a source, read as a path (Field paths), other than `this` itself)
//! cites: 28.3.12, 28.3.9
//! expect: warn
//! flags: --report-trust-admissions
//! diagnostic: storage-held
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

public class Hub
  private owned _f: Conn? := new Conn("f");
  private owned readonly _ev: EventSource<int> := new EventSource<int>();
  public constructor()
    var b := _f!;
    _ev += lambda(x) => Console.WriteLine(b.Name);
  end constructor;
  public async method Go(): Task
    using var s := Domain.Spawn(Fns.Serve, (move _f)!);
    await s;
  end Go;
end Hub;
