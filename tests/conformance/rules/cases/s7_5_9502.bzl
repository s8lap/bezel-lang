//! case: s7_5_9502
//! doc: spec
//! section: 7.5
//! title: Console.In?.Read() is int?, so it does not initialize an int
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the
//!   access. The result type is always nullable
//! cites: 7.5, 7.4
//! expect: reject
//! diagnostic: nullable
//! notes: Harvested from the rev-m63 (cand_nullcond_read_nonnull_reject)
//!   review (corpus-candidates). Adjacent to #10504 (the dropped-read defect
//!   of the same spelling); this row pins the type rule, not the read.
module Conf;
// trace: 7.5: the result of `x?.M` is always nullable, so Console.In?.Read() (int) has type int?; an int?
//   value does not initialize the non-nullable local c: rejected.

public class Program
  public static method Main()
    var c: int := Console.In?.Read();
    Console.WriteLine(c.ToString());
  end Main;
end Program;
