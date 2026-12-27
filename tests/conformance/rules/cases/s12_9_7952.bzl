//! case: s12_9_7952
//! doc: spec
//! section: 12.9
//! title: an out parameter at a ref slot of a function type is rejected
//! rule: A type parameter marked `in` or `out` may therefore not appear there, nor in a `ref`
//!   slot of a function type
//! cites: 12.9, 27.1.1
//! expect: reject
//! diagnostic: position
//! issue: 11612
module Conf;

public interface IEach<out T>
  method Each(scoped f: (ref T) -> ());
end IEach;
