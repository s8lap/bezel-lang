//! case: s12_9_7950
//! doc: spec
//! section: 12.9
//! title: an in parameter at a ref parameter is rejected
//! rule: A `ref` parameter is an input and an output position at once, because the method both
//!   reads and writes the caller's variable.
//! cites: 12.9
//! expect: reject
//! diagnostic: position
//! issue: 11612
module Conf;

public interface ISwap<in T>
  method Swap(ref x: T);
end ISwap;
