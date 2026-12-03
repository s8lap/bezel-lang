//! case: s11_2_9695
//! doc: spec
//! section: 11.2
//! title: an interface method whose parameter list is never closed is rejected
//! rule: "(" ParamList? ")" (":" "owned"? Type)?
//! cites: 11.2, A.4
//! expect: reject
//! diagnostic: expected
//! notes: Harvested from the #10148 review (rev-c67b, probe c01); the accepting twin is s11_2_9697. The member after the unclosed list is
//!     legal, so the single ground is the unclosed `(`.
module Conf;

public interface I
  method Foo(x: int;
  method A(): int;
end I;
