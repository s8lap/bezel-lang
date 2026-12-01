//! case: s1_4_0013
//! doc: spec
//! section: 1.4
//! title: a reserved word used as an enum constant name is rejected
//! rule: Reserved words may not be used as identifiers, except for the contextual keywords listed in
//!   Appendix B which have meaning only in specific syntactic positions.
//! cites: 1.4, B.1, 10.1
//! expect: reject
//! diagnostic: reserved word
//! issue: 9983
//! notes: `out` is unconditionally reserved (Appendix B.1) and the enum constant grammar takes an
//!   Identifier in the name slot. The program is otherwise legal. The accepting twin is the last case
//!   of this group. Harvested from the #9983 review (rev-m17m18).
module Conf;

public enum E
  A, out;
end E;

public class Program
  public static method Main()
    Console.WriteLine("x");
  end Main;
end Program;
