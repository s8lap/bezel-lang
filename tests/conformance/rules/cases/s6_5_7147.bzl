//! case: s6_5_7147
//! doc: spec
//! section: 6.5
//! title: a constant shift of the int width's last count takes the left operand's type
//! rule: A shift's result type is the type of its left operand
//!   ... Within the domain, bits shifted beyond the left operand's width are discarded
//!   silently — that is the operation, exactly as `&` discards bits — and the result
//!   never faults.
//! cites: 6.5, 4.2, 17.14
//! expect: run
//! stdout: -2147483648
//! issue: 11464
//! notes: Harvested from the #11464 review's corpus-candidates
//!   (control_11464_literal_twin_int_shift_31). The count 31 is the int
//!   width's last (§6.5's domain `0..31` for the 32-bit types), so the
//!   operation is inside the domain and never faults; the result type is the
//!   left operand's type, `int`, and the bit shifted out of the width is
//!   discarded, leaving the int minimum (§4.2's int range). The corpus's own
//!   search for the result-type sentence ("A shift's result type is the type
//!   of its left operand") found no row that used it.
module Conf;
import System;

public class K
  public const R: int := 1 << 31;
end K;

public class Program
  public static method Main(): int
    Console.WriteLine($"{K.R}");
    return 0;
  end Main;
end Program;
