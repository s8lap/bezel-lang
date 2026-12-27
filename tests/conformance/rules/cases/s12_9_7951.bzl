//! case: s12_9_7951
//! doc: spec
//! section: 12.9
//! title: an out parameter at a ref parameter is rejected
//! rule: A `ref` parameter is an input and an output position at once, because the method both
//!   reads and writes the caller's variable.
//! cites: 12.9
//! expect: reject
//! diagnostic: position
//! issue: 11612
module Conf;

public interface IFill<out T>
  method Fill(ref x: T);
end IFill;
