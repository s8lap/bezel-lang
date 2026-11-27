//! case: l9_8_9902
//! doc: stdlib
//! section: 9.8
//! title: a Range value's readonly Step property cannot be assigned outside a constructor
//! rule: public readonly property Step: long;             // default 1; signed to support descending
//! cites: 9.8, 23.1
//! expect: reject
//! diagnostic: read-only property
//! notes: Harvested from the #9497 review (r43-rev-m242-9497, m1_write_step). Stdlib 9.8 declares `Step` as
//!   a `readonly property`, and spec 23.1 admits an assignment to a `readonly` auto-property only in a
//!   field initializer or a constructor; `Main` is neither, so `r.Step := 5` is a compile error. The
//!   accepting twin is the read in l9_8_9900.
module Conf;

public class Program
  public static method Main(): int
    var r := 1..10 step 2;
    r.Step := 5;
    Console.WriteLine($"{r.Step}");
    return 0;
  end Main;
end Program;
