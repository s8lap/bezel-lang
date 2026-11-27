//! case: s7_5_9700
//! doc: spec
//! section: 7.5
//! title: an instance method called through ?. on a non-null receiver performs the call
//! rule: otherwise it performs the access. The result type is always nullable
//! cites: 7.5, 22.12
//! expect: run
//! stdout: 2
//! notes: Harvested from the #9651 review (r43-rev-c149-9651, probe notes and the instance twin of its
//!   static_through_null_cond test). The receiver `h` is non-null, so `h?.I(1)` performs the call and
//!   yields 1 + 1 = 2, then `?? 0` is not taken. Accepting control beside the static-member refusal.
module Conf;

public class H
  public method I(x: int): int => x + 1;
end H;

public class Program
  public static method Main(): int
    var h: H? := new H();
    Console.WriteLine(h?.I(1) ?? 0);
    return 0;
  end Main;
end Program;
