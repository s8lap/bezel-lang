//! case: s11_2_9851
//! doc: spec
//! section: 11.2
//! title: an abstract class that leaves out a property of an interface it lists is rejected
//! rule: A member that the class neither implements nor inherits in a matching form is declared
//!   `public abstract` (§12.5), and leaving it out is a compile error at the class
//! cites: 11.2, 12.5
//! expect: reject
//! diagnostic: `Size`
//! issue: 11330
module Conf;

public interface ISized
  readonly property Size: int;
end ISized;

public abstract class Base: ISized
  public method Twice(): int => 2;
end Base;
