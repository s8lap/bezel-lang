//! case: s22_5_9932
//! doc: spec
//! section: 22.5
//! title: a default that calls an instance method of Object through this is rejected
//! rule: reference instance state (`this`, instance fields, instance properties) — the default belongs to the
//!   method's signature, not to a particular receiver's frame
//! cites: 22.5
//! expect: reject
//! diagnostic: instance state
//! notes: Harvested from the #9488 review (r43-rev-m210-9488, probe r07). The default expression names
//!   instance state, which 22.5 forbids; nothing else in the file is an error. Accepting twin:
//!   s22_5_9921.
module Conf;

public class K
  public method M(a: int := this.GetHashCode()): int => a;
end K;

public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
