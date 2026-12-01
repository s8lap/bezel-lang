//! case: s7_5_9974
//! doc: spec
//! section: 7.5
//! title: a ?. read through the bound of a generic class's type parameter yields the member or null
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access. The result type is
//!   always nullable
//! cites: 7.5, 14.2, 31.4
//! expect: run
//! output: boom
//!   boxnull
//! issue: 9999
//! notes: The receiver v is a T? with T bound to Exception at class level (14.2). With a present
//!   value the access reads Message; with null it does not occur and ?? supplies boxnull.
module Conf;
// trace: Box<MyEx>.Msg(a): v is non-null, the access reads Message "boom"
// trace: Box<MyEx>.Msg(null): v is null, ?. yields null, ?? "boxnull" selects boxnull

public class MyEx: Exception
  public constructor(m: string) base(m); end constructor;
end MyEx;

public class Box<T> where T: Exception
  public constructor() end constructor;
  public method Msg(v: T?): string
    return v?.Message ?? "boxnull";
  end Msg;
end Box;

public class Program
  public static method Main()
    using var a := new MyEx("boom");
    using var b := new Box<MyEx>();
    Console.WriteLine(b.Msg(a));
    Console.WriteLine(b.Msg(null));
  end Main;
end Program;
