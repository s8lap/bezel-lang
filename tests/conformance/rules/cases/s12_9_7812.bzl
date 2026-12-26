//! case: s12_9_7812
//! doc: spec
//! section: 12.9
//! title: an in parameter in a sink that constrains a method's type parameter is rejected
//! rule: A constraint on a method's own type parameter is an input position, because the caller
//!   chooses the type argument
//! cites: 12.9
//! expect: reject
//! diagnostic: position
//! issue: 11383
module Conf;

public interface ISink<in T>
  method Take(x: T);
end ISink;

public interface IGive<in T>
  method Give<U>(x: U): int where U: ISink<T>;
end IGive;
