//! case: s12_9_7807
//! doc: spec
//! section: 12.9
//! title: an out parameter may not be the constraint of a method's type parameter
//! rule: A constraint on a method's own type parameter is an input position, because the caller
//!   chooses the type argument
//! cites: 12.9
//! expect: reject
//! diagnostic: position
//! issue: 11383
module Conf;

public interface ITake<out T>
  method Take<U>(x: U): int where U: T;
end ITake;
