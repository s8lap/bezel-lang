//! case: s1_4_0008
//! doc: spec
//! section: 1.4
//! title: a reserved word used as an interface method parameter name is rejected
//! rule: Reserved words may not be used as identifiers
//! cites: 1.4, B.1, 11.2
//! expect: reject
//! diagnostic: reserved
//! notes: Harvested from the #9955 review (rev-m02m03, probe p5_interface). `out` is unconditionally
//!   reserved (B.1); an interface method's parameter list is the A.4 ParamList. Twin of s1_4_0005 at the
//!   interface-member position.
module Conf;

public interface I
  method M(out: int): int;
end I;

public class Program
  public static method Main()
  end Main;
end Program;
