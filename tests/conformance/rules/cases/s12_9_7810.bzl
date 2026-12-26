//! case: s12_9_7810
//! doc: spec
//! section: 12.9
//! title: an out parameter in a sink that constrains a method's type parameter is admitted
//! rule: A constraint on a method's own type parameter is an input position, because the caller
//!   chooses the type argument
//! cites: 12.9
//! expect: accept
//! issue: 11383
module Conf;

public interface ISink<in T>
  method Take(x: T);
end ISink;

public interface ITake<out T>
  method Take<U>(x: U): int where U: ISink<T>;
end ITake;
