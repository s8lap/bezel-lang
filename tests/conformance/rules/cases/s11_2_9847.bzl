//! case: s11_2_9847
//! doc: spec
//! section: 11.2
//! title: a closed class that leaves out a member of an interface it lists is rejected
//! rule: A member that the class neither implements nor inherits in a matching form is declared
//!   `public abstract` (§12.5), and leaving it out is a compile error at the class
//! cites: 11.2, 11.7, 12.5
//! expect: reject
//! diagnostic: Count
//! issue: 11330
module Conf;

public interface ICount
  method Count(): int;
end ICount;

public closed class Base: ICount
  public method Twice(): int => 2;
end Base;

public sealed class Two: Base
  public method Count(): int => 2;
end Two;
