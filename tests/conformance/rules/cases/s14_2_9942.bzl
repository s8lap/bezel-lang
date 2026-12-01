//! case: s14_2_9942
//! doc: spec
//! section: 14.2
//! title: a nullable open type argument C<B?> is refused in an interface method signature
//! rule: `C<W?>` fails `notnull`, `class`, `value` and every type bound
//! cites: 14.2
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 10065
//! notes: Harvested from the rev-c29 (#10065) review (probe c05_interface_site_nullable_refused; written
//!   fresh from 14.2 case 2)
module Conf;
// trace: C<T> where T: IFoo is a type bound. The parameter type C<B?>? in I<B>'s method names C at a nullable argument, which fails every type bound: rejected at that naming. With C<B>? it is legal.

public interface IFoo
  method F(): int;
end IFoo;

public class C<T> where T: IFoo
end C;

public interface I<B> where B: IFoo
  method M(c: C<B?>?);
end I;
