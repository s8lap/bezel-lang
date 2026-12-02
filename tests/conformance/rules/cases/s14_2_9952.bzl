//! case: s14_2_9952
//! doc: spec
//! section: 14.2
//! title: a nullable container of a non-null type argument satisfies an interface bound
//! rule: A type-bound constraint — naming a class or interface — implies non-null T.
//! cites: 14.2, 7.1
//! expect: accept
//! issue: 10081
//! notes: Harvested by R44 h09 from the m54d review probe; verdict traced from the cited sentence.
module Conf;
// trace: `C<B>?` puts the `?` on the container, not on the argument; the argument B is non-null and its bound IFoo guarantees conformance to C's bound by rule 6. Admitting twin of m54a.

public interface IFoo
  method F(): int;
end IFoo;
public class Impl(): IFoo
  public method F(): int => 1;
end Impl;
public class C<T> where T: IFoo
end C;
public class W
  public method M<B>(c: C<B>?) where B: IFoo
  end M;
end W;
