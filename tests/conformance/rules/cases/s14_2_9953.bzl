//! case: s14_2_9953
//! doc: spec
//! section: 14.2
//! title: a nullable type argument at a class with no type bound has nothing to fail
//! rule: A type-bound constraint — naming a class or interface — implies non-null T.
//! cites: 14.2, 7.1
//! expect: accept
//! issue: 10081
//! notes: Harvested by R44 h09 from the m54e review probe; verdict traced from the cited sentence.
module Conf;
// trace: C<T> declares no constraint, so the nullable argument B? at C<B?> fails no bound; B's own bound IFoo applies to B at M, not to C. Admitting twin of m54a, differing by C's missing bound.

public interface IFoo
  method F(): int;
end IFoo;
public class C<T>
end C;
public class W
  public method M<B>(c: C<B?>?) where B: IFoo
  end M;
end W;
