//! case: s22_16_9906
//! doc: spec
//! section: 22.16
//! title: a requires clause comparing a record's field to a constant is a bool and is admitted
//! rule: Each clause's expression is of type `bool`
//! cites: 22.16, 4.1
//! expect: accept
//! issue: 10037
//! notes: Harvested from the rev-m44 (#10037) review (reject matrix probe req_rec_ok; admitting twin of
//!   the previous case, written fresh from 22.16)
module Conf;
// trace: requires(r.x > 0): r.x is an int, the comparison is of type bool: admitted.

public record R(x: int);

public class Program
  public method M(r: R)
    requires(r.x > 0)
  end M;
end Program;
