//! case: s4_7_7051
//! doc: spec
//! section: 4.7
//! title: any two unit values are equal
//! rule: Any two `()` values are equal: `() = ()` is `true` and `() <> ()` is
//!   `false`
//! cites: 4.7, 8.4
//! expect: run
//! output: True
//!   False
//! notes: Harvested from the #11417 review's corpus-candidates (p01). The unit
//!   type has exactly one value, so every pair of unit values is equal: the
//!   equality answers true and its negation answers false.
module Conf;
import System;
public class Program
  public static method Main(): int
    Console.WriteLine((() = ()).ToString());
    Console.WriteLine((() <> ()).ToString());
    return 0;
  end Main;
end Program;
