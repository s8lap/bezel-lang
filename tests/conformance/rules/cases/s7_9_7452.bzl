//! case: s7_9_7452
//! doc: spec
//! section: 7.9
//! title: a bare T field assigned by its only constructor is accepted and reads back
//! rule: Every non-nullable field must be either:
//! cites: 7.10
//! expect: run
//! output: 5
//! issue: 10182
//! notes: harvested from the rev-m02-ff1 review (d04); the assigning counterpart of s7_9_7451
module Conf;
public class Box<T>
  public v: T;
  public constructor(x: T)
    v := x;
  end constructor;
end Box;
public class Program
  public static method Main(): int
    using var b := new Box<string>("hello");
    Console.WriteLine(b.v.Length);
    return 0;
  end Main;
end Program;
