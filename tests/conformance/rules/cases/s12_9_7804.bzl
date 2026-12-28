//! case: s12_9_7804
//! doc: spec
//! section: 12.9
//! title: an out parameter nested in an argument of an invariant base is rejected
//! rule: Nested arguments compose as above, and an argument that does not mention T is not
//!   restricted.
//! cites: 12.9
//! expect: reject
//! diagnostic: position
//! issue: 11383
module Conf;

public interface IHold<T>
  method Put(x: T);
end IHold;

public interface IProducer<out T>
  method Get(): T;
end IProducer;

public interface IOut<out T>: IHold<IProducer<T>>
end IOut;
