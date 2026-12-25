//! case: s10_2_7170
//! doc: spec
//! section: 10.2
//! title: an enum member's value whose SELECTED branch carries a fault is refused
//! rule: Values must be compile-time constants (§17.14) of the underlying type …
//!   An evaluation fault — integer or `decimal` overflow, division or `mod` by zero,
//!   a shift count outside the §6.5 domain — is a compile error at the constant
//!   expression, never a deferred runtime fault
//! cites: 10.2, 17.14
//! expect: reject
//! diagnostic: contains a division or modulo by zero
//! issue: 11445
//! notes: Harvested from the #11445 review's corpus-candidates
//!   (s17_14_11445_enum_member_selected_divzero). The member's value is an
//!   enum constant and so a constant expression (§10.2), and the branch the
//!   condition selects is the one evaluated: its division by zero is an
//!   evaluation fault, and a faulting constant expression is a compile error
//!   at the constant expression, never a deferred runtime fault. The
//!   accepting twin s10_2_7171 is the same member whose UNTAKEN branch
//!   carries the fault. The corpus's own search for this section's sentence
//!   ("Values must be compile-time constants") found no row that used it, and
//!   its search for the fault sentence of §17.14 found no row at an enum
//!   member's value.
module Conf;
import System;

public enum E
  A := (if true then 5 / 0 else 1),
  B;
end E;

public class Program
  public static method Read(): int
    Console.WriteLine(E.A);
    return 0;
  end Read;
end Program;
