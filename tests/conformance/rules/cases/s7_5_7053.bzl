//! case: s7_5_7053
//! doc: spec
//! section: 7.5
//! title: a null-conditional read of a DateTime component performs the access
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//!   The result type is always nullable:
//! cites: 7.5
//! expect: run
//! output: 2024
//! notes: Harvested from the #11417 review's corpus-candidates (q01). The
//!   receiver is present, so the access happens and the component's value is
//!   read; the result type is `int?`, so the local is nullable and the `??`
//!   right arm is not taken.
module Conf;
import System;
public class Program
  public static method Main(): int
    var d := new DateTime(2024, 5, 6);
    var y: int? := d?.Year;
    Console.WriteLine((y ?? -1).ToString());
    return 0;
  end Main;
end Program;
