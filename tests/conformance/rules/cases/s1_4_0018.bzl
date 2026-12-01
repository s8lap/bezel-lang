//! case: s1_4_0018
//! doc: spec
//! section: 1.4
//! title: a visibility keyword with no member after it is rejected
//! rule: FieldDecl       ::= Visibility "static"? ("owned" | "scoped")? "readonly"?
//!   EqualityClause? Identifier ":" Type (":=" Expression)? ";"
//! cites: 1.4, A.4
//! expect: reject
//! diagnostic: expected field name or member kind keyword
//! issue: 10011
//! notes: Harvested from the #10011 review (rev-c16m16m25, probe a_dangling_visibility_reject). A
//!   member starts with a visibility keyword (A.4), and a field declaration continues with an
//!   Identifier, a colon and a type. Here `public` is followed directly by the class's closing `end`,
//!   so no member of any kind is formed: the file is rejected. The accepting twin is s1_4_0019, which
//!   differs only in that the visibility keyword begins a complete field declaration.
module Conf;
// trace: `public` is a Visibility and nothing after it starts FieldDecl's Identifier (or any other
// trace: member form), so the class body is malformed at the keyword/`end` and the file is rejected

public class C
  public
end C;
