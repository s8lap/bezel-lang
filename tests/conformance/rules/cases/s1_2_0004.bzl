//! case: s1_2_0004
//! doc: spec
//! section: 1.2
//! title: an extension clause written inside a block comment is not an extension clause
//! rule: Whitespace and comments separate tokens but are not themselves tokens.
//!   ... InterfaceDecl   ::= Visibility? "interface" Identifier GenericParams?
//!   ... Inheritance?
//!   ... GenericConstraints*
//!   ... InterfaceMember* "end" Identifier? ";"
//! cites: 1.2, 11.2, A.3
//! expect: accept
//! notes: Harvested from the #7669 review (rev-n12's r3_comment_contains_base).
//!   The must-not-join control for the COMMENT spelling, the mirror of
//!   s1_2_0003's blank-line control: a `:` inside a comment opens nothing.
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: The block comment runs from `/*` to the first `*/` and is not a token,
// so the `: IDisposable` inside it is comment text. The interface's optional
// Inheritance clause is absent and the interface extends nothing.

public interface IFakeProbe
  /* : IDisposable */
  method Dispose();
end IFakeProbe;
