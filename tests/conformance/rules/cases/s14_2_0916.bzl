//! case: s14_2_0916
//! doc: spec
//! section: 14.2
//! title: an unconstrained type parameter forwarded to a where-T-value generic is rejected
//! rule: A derived-property constraint is guaranteed only by `P`'s carrying the same constraint, since nothing is inferred
//! cites: 14.2, 3.6
//! expect: reject
//! diagnostic: value
//! notes: Harvested from the #9585 review (rev-m09m13, probe cand_s14_2_value_fwd_reject_b01). The
//!   mirror of s14_2_0914: `Mid<T>` carries no constraint, so nothing guarantees `value` at its
//!   substitutions (14.2: nothing is inferred), and `G.Id<T>` requires it. The only difference from the
//!   admitting twin is the missing `where T: value` on `Mid`.
module Conf;

public class G
  public static method Id<T>(x: T): T where T: value => x;
  public static method Mid<T>(x: T): T => G.Id<T>(x);
end G;

public class Program
  public static method Main()
    Console.WriteLine(G.Mid<int>(1));
  end Main;
end Program;
