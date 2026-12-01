//! case: s1_4_0006
//! doc: spec
//! section: 1.4
//! title: a reserved word used as a constructor parameter name is rejected
//! rule: Reserved words may not be used as identifiers
//! cites: 1.4, B.1, 22.7
//! expect: reject
//! diagnostic: reserved
//! notes: Harvested from the #9955 review (rev-m02m03, probe p3_ctor). `ref` is unconditionally reserved
//!   (B.1); a constructor's parameter list is the same A.4 ParamList, whose name slot is an Identifier.
//!   Twin of s1_4_0005 at the constructor position.
module Conf;

public class C
  public constructor(ref: int)
    Console.WriteLine(ref);
  end constructor;
end C;

public class Program
  public static method Main()
  end Main;
end Program;
