//! case: s11_2_9696
//! doc: spec
//! section: 11.2
//! title: an interface method whose parameter list is never closed before `end` is rejected
//! rule: "(" ParamList? ")" (":" "owned"? Type)?
//! cites: 11.2, A.4
//! expect: reject
//! diagnostic: expected
//! notes: Harvested from the #10148 review (rev-c67b, probe c02, last-member shape); the accepting twin is s11_2_9697.
module Conf;

public interface I
  method A(): int;
  method Foo(x: int
end I;
