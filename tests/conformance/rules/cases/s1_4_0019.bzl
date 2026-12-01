//! case: s1_4_0019
//! doc: spec
//! section: 1.4
//! title: a visibility keyword that begins a complete field declaration is admitted
//! rule: FieldDecl       ::= Visibility "static"? ("owned" | "scoped")? "readonly"?
//!   EqualityClause? Identifier ":" Type (":=" Expression)? ";"
//! cites: 1.4, A.4
//! expect: run
//! stdout: 5
//! issue: 10011
//! notes: Accepting twin of s1_4_0018 (harvested from the #10011 review): the same class with a
//!   complete field declaration after `public`.
module Conf;
// trace: Visibility `public`, Identifier `x`, ":" , Type `int`, ":=" 5, ";" is a FieldDecl; Main
// trace: reads it back and prints 5

public class C
  public x: int := 5;
end C;

public class Program
  public static method Main()
    var c := new C();
    Console.WriteLine(c.x);
  end Main;
end Program;
