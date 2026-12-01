//! case: s22_16_9907
//! doc: spec
//! section: 22.16
//! title: a requires clause whose expression is a value of a type-parameter type is refused
//! rule: Each clause's expression is of type `bool`
//! cites: 22.16, 4.1
//! expect: reject
//! diagnostic: bool
//! issue: 10037
//! notes: Harvested from the rev-m44 (#10037) review (reject matrix probe req_generic; written fresh from
//!   22.16 and 4.1)
module Conf;
// trace: requires(t) names t: T, an unconstrained type parameter: its type is not bool for every T and no conversion to bool exists: rejected at the clause expression. Taking a bool parameter f and writing requires(f) is legal.

public class Program
  public method M<T>(t: T)
    requires(t)
  end M;
end Program;
