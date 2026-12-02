//! case: s7_5_9990
//! doc: spec
//! section: 7.5
//! title: x?.Message over a type parameter bounded by Exception performs the access like x.Message
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 14.2, 31.4
//! expect: run
//! output: y
//!   y
//! issue: 10021
//! notes: Harvested from the m86 (#10021) probes (case_02).
module Conf;
// trace: x is non-null, so `x?.Message` performs the access and yields the message y (nullable string coalesced with `??`); the `.` spelling prints y too.
public class Gen
  public static method Cond<T>(x: T): string where T: Exception
    return x?.Message ?? "n";
  end Cond;
  public static method Dot<T>(x: T): string where T: Exception
    return x.Message;
  end Dot;
end Gen;
public class Program
  public static method Main(): int
    using var e := new Exception("y");
    Console.WriteLine(Gen.Cond<Exception>(e));
    Console.WriteLine(Gen.Dot<Exception>(e));
    return 0;
  end Main;
end Program;
