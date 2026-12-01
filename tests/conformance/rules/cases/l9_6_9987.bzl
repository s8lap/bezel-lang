//! case: l9_6_9987
//! doc: stdlib
//! section: 9.6
//! title: string.Equals(other, ignoreCase) with a named second argument compares case-insensitively
//! rule: public pure method Equals(other: string?, ignoreCase: bool): bool;
//! cites: 9.6, 22.6
//! expect: run
//! output: True
//! issue: 9957
//! notes: String declares a two-argument Equals(other: string?, ignoreCase: bool), so the call binds that
//!   declared form and the case-folded forms of Mon and mon agree. Harvested from the #9957 review
//!   (r44-m05-9957); a call on a known receiver must not be measured against the universal one-
//!   argument Object.Equals.
module Conf;

public class Program
  public static method Main(): int
    var s := "Mon";
    var b := s.Equals("mon", ignoreCase := true);
    Console.WriteLine(b);
    return 0;
  end Main;
end Program;
