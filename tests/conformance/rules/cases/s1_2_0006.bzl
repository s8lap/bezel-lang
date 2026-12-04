//! case: s1_2_0006
//! doc: spec
//! section: 1.2
//! title: an interface's base list may continue after a comma at the start of a line ending in a block comment
//! rule: Whitespace and comments separate tokens but are not themselves tokens.
//!   ... Inheritance     ::= ":" InheritItem ("," InheritItem)* ","?
//! cites: 1.2, 11.2, A.3
//! expect: accept
//! issue: 10279
//! notes: Harvested from the #10271/#10279 review (rev-n12's
//!   r28_comma_trailing_block_comment). The comment form of s1_2_0005.
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: The block comment is not a token and the comma separates two
// InheritItems in A.3's Inheritance production, which is not line-bounded, so
// the continuation line completes the base list: the interface extends
// IEquatable<int> and IDisposable.

public interface IFakeProbe: IEquatable<int> /* c */
  , IDisposable
  method Dispose();
end IFakeProbe;
