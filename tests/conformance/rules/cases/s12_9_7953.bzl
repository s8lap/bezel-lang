//! case: s12_9_7953
//! doc: spec
//! section: 12.9
//! title: an unmarked parameter may stand at a ref parameter
//! rule: A type parameter marked `in` or `out` may therefore not appear there, nor in a `ref`
//!   slot of a function type
//! cites: 12.9
//! expect: quiet
//! issue: 11612
module Conf;

public interface ISwap<T>
  method Swap(ref x: T);
end ISwap;
