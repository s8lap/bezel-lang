//! case: s22_16_9905
//! doc: spec
//! section: 22.16
//! title: a requires clause whose expression is a record value is refused: the clause is of type bool
//! rule: Each clause's expression is of type `bool`
//! cites: 22.16, 4.1
//! expect: reject
//! diagnostic: bool
//! issue: 10037
//! notes: Harvested from the rev-m44 (#10037) review (reject matrix probe req_rec; written fresh from
//!   22.16 and 4.1 (no implicit conversion to bool))
module Conf;
// trace: requires(r) names the record parameter r, of type R. 22.16: the clause's expression is of type bool, and 4.1 admits no conversion from any other type: rejected at the clause expression.

public record R(x: int);

public class Program
  public method M(r: R)
    requires(r)
  end M;
end Program;
