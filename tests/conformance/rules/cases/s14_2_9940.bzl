//! case: s14_2_9940
//! doc: spec
//! section: 14.2
//! title: C<B?> under where T: hashable is admitted when B carries hashable
//! rule: satisfies `hashable` exactly where `W` carries `hashable`
//! cites: 14.2, 3.6
//! expect: accept
//! issue: 10065
//! notes: Harvested from the rev-c29 (#10065) review (probe c02_hashable_nullable_admitted; written fresh
//!   from 14.2 case 2 (a nullable argument is only refused by type bounds, not by hashable))
module Conf;
// trace: C<T> where T: hashable, named as C<B?> in W<B> where B: hashable: the nullable argument satisfies hashable exactly where B carries hashable, and it does: admitted.

public class C<T> where T: hashable
end C;

public class W<B> where B: hashable
  private _c: C<B?>?;
end W;
