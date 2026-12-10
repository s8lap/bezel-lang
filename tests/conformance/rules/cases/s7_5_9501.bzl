//! case: s7_5_9501
//! doc: spec
//! section: 7.5
//! title: Console.In?.ReadLine() has a nullable result, so it does not
//!   initialize a non-nullable string
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the
//!   access. The result type is always nullable
//! cites: 7.5, 7.4
//! expect: reject
//! diagnostic: nullable
//! notes: Harvested from the rev-m63 (cand_nullcond_readline_nonnull_reject)
//!   review (corpus-candidates). Adjacent to #10504 (the dropped-read defect
//!   of the same spelling); this row pins the type rule, not the read.
module Conf;
// trace: 7.5: the result of `x?.M` is always nullable, so Console.In?.ReadLine() has type string?; a string?
//   value does not initialize the non-nullable local s: rejected.

public class Program
  public static method Main()
    var s: string := Console.In?.ReadLine();
    Console.WriteLine(s);
  end Main;
end Program;
