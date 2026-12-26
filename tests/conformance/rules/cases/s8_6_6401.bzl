//! case: s8_6_6401
//! doc: spec
//! section: 8.6
//! title: a record that an instance method builds over boxed and string arguments may be returned
//! rule: Boxed values are runtime-managed
//! cites: 8.6, 9.7, 37.8
//! expect: run
//! output: k
//!   False
//!   False
module Conf;

public class Thing
  public X: int := 6;
end Thing;

public record Ob(V: Object?);

public class C
  public constructor() end constructor;
  public method OfString(k: string): Ob => new Ob(k);
  public method OfLength(k: string): Ob => new Ob(k.Length + 3);
  public method OfField(t: Thing): Ob => new Ob(t.X);
end C;

public class Program
  public static method Main()
    using var c := new C();
    using var t := new Thing();
    Console.WriteLine($"{c.OfString("k").V}");
    Console.WriteLine(c.OfLength("k").V is null);
    Console.WriteLine(c.OfField(t).V is null);
  end Main;
end Program;
