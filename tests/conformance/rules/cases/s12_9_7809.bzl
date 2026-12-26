//! case: s12_9_7809
//! doc: spec
//! section: 12.9
//! title: an out parameter in a producer that constrains a method's type parameter is rejected
//! rule: A constraint on a method's own type parameter is an input position, because the caller
//!   chooses the type argument
//! cites: 12.9
//! expect: reject
//! diagnostic: position
//! issue: 11383
module Conf;

public interface IProducer<out T>
  method Get(): T;
end IProducer;

public interface ITake<out T>
  method Take<U>(x: U): int where U: IProducer<T>;
end ITake;
