//! case: s1_2_0001
//! doc: spec
//! section: 1.2
//! title: an interface's extension clause may be written after a blank line
//! rule: Whitespace and comments separate tokens but are not themselves tokens.
//!   ... Inheritance     ::= ":" InheritItem ("," InheritItem)* ","?
//! cites: 1.2, 11.2, A.3
//! expect: accept
//! notes: Harvested from the #7669 review (rev-n02's s11_2_0770). The reviewer's
//!   probes were about scripts/check_disposal_family_chain.py, which read this
//!   spelling WITHOUT its base list (a fail-open); the compiler admits it and
//!   the checker now agrees, so the shape is worth pinning as a spec rule.
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: `public interface IFoo` then a blank line then `: IDisposable`. The
// blank line is whitespace, not a token, so the `:` opens the interface's
// Inheritance clause (A.3), and IFoo extends IDisposable.

public interface IFoo

  : IDisposable
  method Dispose();
end IFoo;
