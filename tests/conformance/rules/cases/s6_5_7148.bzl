//! case: s6_5_7148
//! doc: spec
//! section: 6.5
//! title: a named constant's value as the shift count is checked against the domain
//! rule: A count outside the domain — negative, or ≥ width — is a fault: a compile error
//!   when the count is a compile-time constant (§17.14), and `OverflowException` at
//!   runtime otherwise.
//! cites: 6.5, 17.14
//! expect: reject
//! diagnostic: shift count
//! issue: 11464
//! notes: Harvested from the #11464 review's corpus-candidates
//!   (control_11464_named_const_out_of_domain_count_refused). The count here
//!   is a NAMED constant, not a literal: the rule's own words make the count
//!   a compile-time constant by value, so the count the compiler sees is 32
//!   and the int width's domain `0..31` is exceeded. The corpus's existing
//!   shift-count row (s6_5_0004) counts with a literal; this row counts with
//!   a constant reference.
module Conf;
import System;

public class K
  public const X: int := 1;
  public const R: int := X << 32;
end K;

public class Program
  public static method Main(): int
    Console.WriteLine($"{K.R}");
    return 0;
  end Main;
end Program;
