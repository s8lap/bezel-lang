//! case: s12_9_7805
//! doc: spec
//! section: 12.9
//! title: an out parameter in a sink of sinks is an output position and is admitted
//! rule: Nested arguments compose as above, and an argument that does not mention T is not
//!   restricted.
//! cites: 12.9
//! expect: accept
//! issue: 11383
module Conf;

public interface ISink<in T>
  method Take(x: T);
end ISink;

public interface IOut<out T>: ISink<ISink<T>>
end IOut;
