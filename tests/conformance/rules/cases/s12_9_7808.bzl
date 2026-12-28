//! case: s12_9_7808
//! doc: spec
//! section: 12.9
//! title: an in parameter may be the constraint of a method's type parameter
//! rule: A constraint on a method's own type parameter is an input position, because the caller
//!   chooses the type argument
//! cites: 12.9
//! expect: accept
//! issue: 11383
module Conf;

public interface ITake<in T>
  method Take<U>(x: U): int where U: T;
end ITake;
