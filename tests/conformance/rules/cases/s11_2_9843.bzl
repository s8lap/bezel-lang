//! case: s11_2_9843
//! doc: spec
//! section: 11.2
//! title: override on a member that only implements an interface member is rejected
//! rule: On a class, a member that implements an interface member is marked `override` only
//!   where it also overrides a virtual member of a base class.
//! cites: 11.2, 12.1
//! expect: reject
//! diagnostic: override
//! issue: 10934
module Conf;

public interface ICount
  method Count(): int;
end ICount;

public class Two: ICount
  public override method Count(): int => 2;
end Two;
