//! case: s7_5_9977
//! doc: spec
//! section: 7.5
//! title: a ?. read of Message through an Exception-bound type parameter initializes a string?
//!   local
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access. The result type is
//!   always nullable
//! cites: 7.5, 7.1, 31.4
//! expect: run
//! output: boom
//!   tnull
//! issue: 9990
//! notes: Accepting twin of the preceding rejection: the same read, initializing a string? local,
//!   is admitted, and the local holds the message or null.
module Conf;
// trace: Typed(a): the read gives "boom" into the string? local; Typed(null): null, ?? "tnull" selects tnull

public class MyEx: Exception
  public constructor(m: string) base(m); end constructor;
end MyEx;

public class Program
  static method Typed<T>(e: T?): string? where T: Exception
    var s: string? := e?.Message;
    return s;
  end Typed;

  public static method Main()
    using var a := new MyEx("boom");
    Console.WriteLine(Typed<MyEx>(a) ?? "tnull");
    Console.WriteLine(Typed<MyEx>(null) ?? "tnull");
  end Main;
end Program;
