//! case: s1_4_0005
//! doc: spec
//! section: 1.4
//! title: a reserved word used as a method parameter name is rejected
//! rule: Reserved words may not be used as identifiers
//! cites: 1.4, B.1, 22.3
//! expect: reject
//! diagnostic: reserved
//! notes: Harvested from the #9955 review (rev-m02m03, probe p1_method_body_uses). `out` is an
//!   unconditionally reserved word (B.1) and is not one of B.2's contextual keywords, and the parameter
//!   grammar (A.4: `Param ::= ParamModifiers? Identifier ":" Type`) takes an Identifier in the name slot.
//!   The body uses the name as the author means it; every use is a consequence of the one declaration.
//!   Accepting twins: s1_4_0009 (names that merely resemble modifiers) and s22_3_9998 (the modifiers
//!   before a real name).
module Conf;

public class Program
  public static method F(out: string, x: int): int
    Console.WriteLine(out);
    Console.WriteLine(out.Length);
    return x + out.Length;
  end F;
  public static method Main()
    Console.WriteLine(F("a", 1));
  end Main;
end Program;
