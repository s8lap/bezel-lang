//! case: s11_2_9850
//! doc: spec
//! section: 11.2
//! title: an abstract class leaves out a member of an interface that its listed interface extends
//! rule: An `abstract` or `closed` class that lists an interface has every member that the
//!   interface declares or inherits from an interface it extends
//! cites: 11.2, 12.5
//! expect: reject
//! diagnostic: `Id`
//! issue: 11330
module Conf;

public interface IBase
  method Id(): int;
end IBase;

public interface IMore: IBase
  method Name(): string;
end IMore;

public abstract class Base: IMore
  public abstract method Name(): string;
end Base;
