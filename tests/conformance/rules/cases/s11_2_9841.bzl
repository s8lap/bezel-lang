//! case: s11_2_9841
//! doc: spec
//! section: 11.2
//! title: a property does not implement a method of an interface
//! rule: The two members are also of the same kind: a method matches a method, a property a
//!   property, and an indexer an indexer.
//! cites: 11.2
//! expect: reject
//! diagnostic: Val
//! issue: 11133
module Conf;

public interface IValue
  method Val(): int;
end IValue;

public class Three: IValue
  public property Val: int => 3;
end Three;
