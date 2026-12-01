//! case: s14_2_0917
//! doc: spec
//! section: 14.2
//! title: a where-T-class type parameter forwarded to a where-T-value generic is rejected
//! rule: A derived-property constraint is guaranteed only by `P`'s carrying the same constraint, since nothing is inferred
//! cites: 14.2, 3.6
//! expect: reject
//! diagnostic: value
//! notes: Harvested from the #9585 review (rev-m09m13, probe cand_s14_2_value_fwd_reject_b02). `where T: class`
//!   is a different constraint from `where T: value`; the callee's derived-property constraint is
//!   guaranteed only by the forwarder carrying the same constraint, so the class bound does not
//!   satisfy it. The only difference from s14_2_0914's forwarder is the constraint spelling.
module Conf;

public class G
  public static method Id<T>(x: T): T where T: value => x;
  public static method Mid<T>(x: T): T where T: class => G.Id<T>(x);
end G;

public class Program
  public static method Main()
  end Main;
end Program;
