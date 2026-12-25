//! case: s4_7_7052
//! doc: spec
//! section: 4.7
//! title: a record's component of unit type equals the unit value
//! rule: Any two `()` values are equal: `() = ()` is `true` and `() <> ()` is
//!   `false`
//! cites: 4.7, 8.4
//! expect: run
//! output: True
//!   False
//! notes: Harvested from the #11417 review's corpus-candidates (p04). The
//!   component's value is the unit value, so comparing it with the unit value
//!   answers true and the negation answers false.
module Conf;
import System;
public record URec(U: ()) end URec;
public class Program
  public static method Main(): int
    var r := new URec(());
    Console.WriteLine((r.U = ()).ToString());
    Console.WriteLine((r.U <> ()).ToString());
    return 0;
  end Main;
end Program;
