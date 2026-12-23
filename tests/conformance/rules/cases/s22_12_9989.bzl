//! case: s22_12_9989
//! doc: spec
//! section: 22.12
//! title: the static constructor of a generic base runs for a clause subclass
//! rule: Each distinct instantiation has its own static state
//! cites: 22.12, 22.7, 14.1
//! expect: run
//! output: 100 101
//! notes: Trace: B<int> sets c to 100 once; the two constructions take 100 and 101.
module Conf;

public class B<T>
  public static c: int := 0;
  static constructor() c := 100; end constructor;
  public it: T; public seq: int;
  public constructor(v: T) it := v; seq := c; c := c + 1; end constructor;
end B;
public class D(v: int): B<int>(v) end D;
public class Program
  public static method Main(): int
    using var a := new D(1); using var b := new D(1);
    Console.WriteLine($"{a.seq} {b.seq}");
    return 0;
  end Main;
end Program;
