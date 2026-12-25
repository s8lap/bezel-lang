//! case: s10_2_7171
//! doc: spec
//! section: 10.2
//! title: an enum member's value whose UNTAKEN branch carries a fault is admitted
//! rule: Values must be compile-time constants (§17.14) of the underlying type …
//!   an operand that would not be evaluated at run time is not evaluated at compile
//!   time and contributes no fault
//! cites: 10.2, 17.14, 20
//! expect: accept
//! issue: 11445
//! notes: Harvested from the #11445 review's corpus-candidates
//!   (s17_14_11445_enum_member_untaken_branch). The member's value is a
//!   constant expression (§10.2) and the branch the condition does not
//!   select is not evaluated at compile time, so it contributes no fault: the
//!   member is admitted with the selected branch's value. The refusing twin
//!   s10_2_7170 is the same member with the fault in the SELECTED branch. The
//!   case is a library shape because the enum member's value is not rendered
//!   by any conversion the language admits, so there is nothing for a run
//!   case to observe.
module Conf;
import System;

public enum E
  A := (if true then 1 else 5 / 0),
  B;
end E;

public class Program
  public static method Read(): int
    Console.WriteLine(E.A);
    return 0;
  end Read;
end Program;
