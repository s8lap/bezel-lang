//! case: l9_8_9900
//! doc: stdlib
//! section: 9.8
//! title: the four remaining Range properties are read, not called, and carry their declared values
//! rule: public readonly property Step: long;             // default 1; signed to support descending
//! cites: 9.8, 16.3, 16.4
//! expect: run
//! output: 2
//!   True
//!   False
//!   False
//! notes: Harvested from the #9497 review (r43-rev-m242-9497, read.bzl; the producer's l9_8_0012 candidate was
//!   never committed). On `1..10 step 2` the stride `Step` is 2 (a `long`, printed `2`); `IsEndInclusive` is
//!   True (stdlib 9.8: true for `..`); `IsEmpty` is False (the range contains 1, 3, 5, 7, 9) and `IsOpenEnded`
//!   is False (neither endpoint is null). This is the read-spelling twin of l9_8_9901 and l9_8_9902.
module Conf;

public class Program
  public static method Main(): int
    var r := 1..10 step 2;
    Console.WriteLine($"{r.Step}");
    Console.WriteLine($"{r.IsEndInclusive}");
    Console.WriteLine($"{r.IsEmpty}");
    Console.WriteLine($"{r.IsOpenEnded}");
    return 0;
  end Main;
end Program;
