//! case: s1_2_0003
//! doc: spec
//! section: 1.2
//! title: an interface with no extension clause is admitted when a blank line precedes its first member
//! rule: Whitespace and comments separate tokens but are not themselves tokens.
//!   ... InterfaceDecl   ::= Visibility? "interface" Identifier GenericParams?
//!   ... Inheritance?
//!   ... GenericConstraints*
//!   ... InterfaceMember* "end" Identifier? ";"
//! cites: 1.2, 11.2, A.3
//! expect: accept
//! notes: Harvested from the #7669 review (rev-n02's s11_2_0772). The
//!   must-not-join control for s1_2_0001 and s1_2_0002: a member line after a
//!   blank line is NOT an extension clause.
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: The blank line is whitespace, not a token, so the `method Dispose();`
// line is the first InterfaceMember and the optional Inheritance clause is
// absent. The interface extends nothing.

public interface IFoo

  method Dispose();
end IFoo;
