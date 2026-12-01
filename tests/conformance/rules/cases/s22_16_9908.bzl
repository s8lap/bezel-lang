//! case: s22_16_9908
//! doc: spec
//! section: 22.16
//! title: an ensures clause whose expression is the class-typed result is refused
//! rule: Each clause's expression is of type `bool`
//! cites: 22.16, 4.1
//! expect: reject
//! diagnostic: bool
//! issue: 10037
//! notes: Harvested from the rev-m44 (#10037) review (reject matrix probe ens_result_class; written fresh
//!   from 22.16 and 4.1)
module Conf;
// trace: M returns K, a class; ensures(result) reads the result, of type K, not bool: rejected at the clause expression. ensures(true) is a bool constant and legal.

public class K
end K;

public class Program
  public method M(): owned K
    ensures(result)

    return new K();
  end M;
end Program;
