//! case: s31_4_9990
//! doc: spec
//! section: 31.4
//! title: a null-conditional chain read over a type parameter bounded by Exception sees a cause-carrying chain
//! rule: the `(message, cause)` constructor borrows `cause` for the duration of the call and copies its type name, message, stack-trace text, and its own `CauseChain` into the new exception's `CauseChain`
//! cites: 31.4, 7.5, 14.2
//! expect: run
//! output: 1
//!   1
//! issue: 10021
//! notes: Harvested from the m86 (#10021) probes (case_01). Cause-carrying exception, so the degraded zero is distinguishable.
module Conf;
// trace: the exception e is built with one cause, so its CauseChain has exactly one entry; Cond reads it through `?.` (x non-null, so the access is performed, 7.5) and Dot through `.`; both print 1.
public class Gen
  public static method Cond<T>(x: T): int where T: Exception
    return x?.CauseChain?.Count ?? -1;
  end Cond;
  public static method Dot<T>(x: T): int where T: Exception
    return x.CauseChain.Count;
  end Dot;
end Gen;
public class Program
  public static method Main(): int
    using var cause := new Exception("cause");
    using var e := new Exception("y", cause);
    Console.WriteLine(Gen.Cond<Exception>(e));
    Console.WriteLine(Gen.Dot<Exception>(e));
    return 0;
  end Main;
end Program;
