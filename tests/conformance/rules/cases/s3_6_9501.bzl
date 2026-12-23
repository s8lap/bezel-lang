//! case: s3_6_9501
//! doc: spec
//! section: 3.6
//! title: an unbounded type parameter is not an Exception argument for the
//!   cause position
//! rule: A generic body type-checks under the weakest assumption its
//!   constraints establish
//! cites: 3.6, 14.2, 31.4, 5.1
//! expect: reject
//! diagnostic: has a type that is not implicitly convertible
//! notes: Harvested from the rev-m47-ff1
//!   (reject_cause_is_unbounded_type_param) review (corpus-candidates).
module Conf;
// trace: W<T> has no constraint on T, so the body is checked under the assumption that T is an arbitrary type
//   (3.6 rule 2): no conversion of T to Exception exists (5.1), so `new Exception("w", t)` is rejected at the
//   cause argument.
public class Program
  public static method W<T>(t: T): owned Exception
    return new Exception("w", t);
  end W;
  public static method Main(): int
    return 0;
  end Main;
end Program;
