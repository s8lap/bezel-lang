//! case: s11_2_9697
//! doc: spec
//! section: 11.2
//! title: an interface with the parameter list closed is accepted (twin of the unclosed-bracket rejects)
//! rule: "(" ParamList? ")" (":" "owned"? Type)?
//! cites: 11.2, A.4
//! expect: accept
//! notes: Harvested from the #10148 review (rev-c67b); the twin of s11_2_9695 and s11_2_9696 differing by the one closing `)`.
module Conf;

public interface I
  method Foo(x: int);
  method A(): int;
end I;
