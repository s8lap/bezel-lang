//! case: s14_2_9943
//! doc: spec
//! section: 14.2
//! title: a nullable open argument for the T of where T: U is refused
//! rule: a substitution S for `T` satisfies `where T: U` exactly when S is non-nullable
//! cites: 14.2
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 10065
//! notes: Harvested from the rev-c29 (#10065) review (probe c06_param_bound_chain_nullable_refused;
//!   written fresh from 14.2 Type-parameter bounds)
module Conf;
// trace: C<T, U> where T: U needs a non-nullable substitution for T. W<A, B> names C<B?, A> with the nullable argument B? for T: rejected. With C<B, A> (B: A holds) it is legal.

public class C<T, U> where T: U
end C;

public class W<A, B> where B: A
  private _c: C<B?, A>?;
end W;
