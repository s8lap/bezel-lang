//! case: s7_5_9973
//! doc: spec
//! section: 7.5
//! title: a ?. read of Message through a type parameter bound to Exception, whatever the parameter
//!   is named
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access. The result type is
//!   always nullable
//! cites: 7.5, 14.2, 31.4
//! expect: run
//! output: boom
//!   boom
//!   n
//!   n
//! issue: 9999
//! notes: The access of x?.M is the access x.M would perform, and a type parameter bound to
//!   Exception has the Exception surface (14.2, 31.4), so e?.Message reads the string. The
//!   parameter named TException is an in-scope type parameter, not the built-in exception type its
//!   name ends in (#9999).
module Conf;
// trace: G<MyEx>(a): a is non-null, so the access runs: Message "boom"; H<MyEx>(a) likewise
// trace: G<MyEx>(null) and H<MyEx>(null): the receiver is null, the access does not occur, ?? "n" selects n

public class MyEx: Exception
  public constructor(m: string) base(m); end constructor;
end MyEx;

public class Program
  static method G<TException>(e: TException?): string where TException: Exception
    return e?.Message ?? "n";
  end G;

  static method H<T>(e: T?): string where T: Exception
    return e?.Message ?? "n";
  end H;

  public static method Main()
    using var a := new MyEx("boom");
    Console.WriteLine(G<MyEx>(a));
    Console.WriteLine(H<MyEx>(a));
    Console.WriteLine(G<MyEx>(null));
    Console.WriteLine(H<MyEx>(null));
  end Main;
end Program;
