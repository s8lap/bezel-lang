//! case: s22_5_9927
//! doc: spec
//! section: 22.5
//! title: a default naming an instance component through this in a record method is rejected
//! rule: reference instance state (`this`, instance fields, instance properties) — the default belongs to the
//!   method's signature, not to a particular receiver's frame
//! cites: 22.5
//! expect: reject
//! diagnostic: instance state
//! notes: Harvested from the #9488 review (r43-rev-m210-9488, probe r04). The default expression names
//!   instance state, which 22.5 forbids; nothing else in the file is an error. Accepting twin:
//!   s22_5_9925.
module Conf;

public record P(X: int)
  public method M(a: int := this.X): int => a;
end P;

public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
