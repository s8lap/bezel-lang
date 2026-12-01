//! case: s14_2_9944
//! doc: spec
//! section: 14.2
//! title: a nullable open type argument C<B?> is refused at a class-bounded parameter
//! rule: `C<W?>` fails `notnull`, `class`, `value` and every type bound
//! cites: 14.2
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 10065
//! notes: Harvested from the rev-c29 (#10065) review (probe c08_class_bound_nullable_refused; written
//!   fresh from 14.2 case 2)
module Conf;
// trace: C<T> where T: Base is a class bound, a type bound. W<B> where B: Base names C<B?>?, a nullable argument: rejected. With C<B>? it is legal.

public class Base
end Base;

public class C<T> where T: Base
end C;

public class W<B> where B: Base
  private _c: C<B?>?;
end W;
