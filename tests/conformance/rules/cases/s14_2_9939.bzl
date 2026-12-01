//! case: s14_2_9939
//! doc: spec
//! section: 14.2
//! title: a non-null open type argument C<B> for an interface-bounded B is admitted
//! rule: `P` satisfies the constraint exactly when its constraints guarantee it at every substitution
//!   they admit
//! cites: 14.2
//! expect: accept
//! issue: 10065
//! notes: Harvested from the rev-c29 (#10065) review (probe c01_nonnull_open_admitted; admitting twin of
//!   the nullable-argument rejects, written fresh from 14.2 case 1)
module Conf;
// trace: W<B> constrains B: IFoo. The field C<B>? names C at the non-null argument B, whose bound IFoo guarantees where T: IFoo (rule 6): admitted.

public interface IFoo
  method F(): int;
end IFoo;

public class C<T> where T: IFoo
end C;

public class W<B> where B: IFoo
  private _c: C<B>?;
end W;
