//! case: s1_4_0007
//! doc: spec
//! section: 1.4
//! title: a reserved word used as an extern method parameter name is rejected
//! rule: Reserved words may not be used as identifiers
//! cites: 1.4, B.1, 32.10
//! expect: reject
//! diagnostic: reserved
//! notes: Harvested from the #9955 review (rev-m02m03, probe p4_extern). `owned` is unconditionally
//!   reserved (B.1); an ExternParam is a Param (A.4), whose name slot is an Identifier. The signature is
//!   otherwise the shape s32_10_0004 admits.
module Conf;

extern "libc"
  public method puts(owned: string): int;
end;

public class Program
  public static method Main()
  end Main;
end Program;
