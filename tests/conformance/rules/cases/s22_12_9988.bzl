//! case: s22_12_9988
//! doc: spec
//! section: 22.12
//! title: the static constructor of a generic base runs for an implicit base() call
//! rule: Each distinct instantiation has its own static state
//! cites: 22.12, 22.7, 12.8
//! expect: run
//! output: 100 101
//! notes: Trace: D has no constructor; base() of B<string> takes 100 and 101.
module Conf;

public class B<T>
  public static c: int := 0;
  static constructor() c := 100; end constructor;
  public seq: int;
  public constructor() seq := c; c := c + 1; end constructor;
end B;
public class D: B<string> end D;
public class Program
  public static method Main(): int
    using var a := new D(); using var b := new D();
    Console.WriteLine($"{a.seq} {b.seq}");
    return 0;
  end Main;
end Program;
