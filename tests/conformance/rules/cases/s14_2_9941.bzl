//! case: s14_2_9941
//! doc: spec
//! section: 14.2
//! title: a nullable open type argument C<B?> is refused at a type-bound parameter in a body record's field
//! rule: `C<W?>` fails `notnull`, `class`, `value` and every type bound
//! cites: 14.2
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 10065
//! notes: Harvested from the rev-c29 (#10065) review (probe c04_record_site_nullable_refused; written
//!   fresh from 14.2 case 2)
module Conf;
// trace: C<T> where T: IFoo is a type bound. R<B> names C<B?>: a nullable argument fails every type bound, so the field type is rejected at its naming. With C<B> it is legal.

public interface IFoo
  method F(): int;
end IFoo;

public class C<T> where T: IFoo
end C;

public record R<B>(x: int) where B: IFoo
  private _c: C<B?>?;
end R;
