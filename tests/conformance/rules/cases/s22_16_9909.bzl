//! case: s22_16_9909
//! doc: spec
//! section: 22.16
//! title: a constructor requires clause whose expression is a class-typed parameter is refused
//! rule: Each clause's expression is of type `bool`
//! cites: 22.16, 4.1
//! expect: reject
//! diagnostic: bool
//! issue: 10037
//! notes: Harvested from the rev-m44 (#10037) review (reject matrix probe ctor_class; written fresh from
//!   22.16 and 4.1 (the clause position is a constructor))
module Conf;
// trace: The constructor's requires(k) names k: K, a class, not bool: rejected at the clause expression. requires(true) is legal.

public class K
end K;

public class Program
  public constructor(k: K)
    requires(k)
  end constructor;
end Program;
