//! case: s1_2_0002
//! doc: spec
//! section: 1.2
//! title: an interface's extension clause may be written after an own-line comment
//! rule: Whitespace and comments separate tokens but are not themselves tokens.
//!   ... Inheritance     ::= ":" InheritItem ("," InheritItem)* ","?
//! cites: 1.2, 11.2, A.3
//! expect: accept
//! notes: Harvested from the #7669 review (rev-n02's s11_2_0771). The companion
//!   of s1_2_0001 with a comment in place of the blank line.
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: The `//` comment extends to the end of its line and is not a token, so
// the `:` on the next line opens the interface's Inheritance clause (A.3).

public interface IFoo
  // the extension clause is below
  : IDisposable
  method Dispose();
end IFoo;
