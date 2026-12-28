//! case: s12_9_7806
//! doc: spec
//! section: 12.9
//! title: an out interface may extend an invariant interface at an argument without its parameter
//! rule: Nested arguments compose as above, and an argument that does not mention T is not
//!   restricted.
//! cites: 12.9
//! expect: accept
//! issue: 11383
module Conf;

public interface IHold<T>
  method Put(x: T);
end IHold;

public interface IOut<out T>: IHold<string>
  method Get(): T;
end IOut;
