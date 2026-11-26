//! case: s22_5_9929
//! doc: spec
//! section: 22.5
//! title: a default naming an inherited instance field through this is rejected
//! rule: reference instance state (`this`, instance fields, instance properties) — the default belongs to the
//!   method's signature, not to a particular receiver's frame
//! cites: 22.5
//! expect: reject
//! diagnostic: instance state
//! notes: Harvested from the #9488 review (r43-rev-m210-9488, probe r06). The default expression names
//!   instance state, which 22.5 forbids; nothing else in the file is an error. Accepting twin:
//!   s22_5_9921.
module Conf;

public class A
  public X: int := 7;
end A;

public class B : A
  public method M(a: int := this.X): int => a;
end B;

public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
