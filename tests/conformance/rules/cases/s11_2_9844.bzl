//! case: s11_2_9844
//! doc: spec
//! section: 11.2
//! title: override on a member of a class whose base has only a private virtual of that name is rejected
//! rule: On a class, a member that implements an interface member is marked `override` only
//!   where it also overrides a virtual member of a base class.
//! cites: 11.2, 12.1, 12.2
//! expect: reject
//! diagnostic: override
//! issue: 10934
module Conf;

public interface ICount
  method Count(): int;
end ICount;

public class Base
  private virtual method Count(): int => 1;

  public method Use(): int => this.Count();
end Base;

public class Two: Base, ICount
  public override method Count(): int => 2;
end Two;
