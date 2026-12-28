//! case: s12_9_7802
//! doc: spec
//! section: 12.9
//! title: an in interface may not extend an invariant interface at its parameter
//! rule: Whoever holds an interface can use it as any interface that it extends, just as if a
//!   member had returned that interface, so each extended interface is an output position. An
//!   argument there composes with the variance of the base's parameter
//! cites: 12.9
//! expect: reject
//! diagnostic: position
//! issue: 11383
module Conf;

public interface IHold<T>
  method Put(x: T);
end IHold;

public interface IIn<in T>: IHold<T>
end IIn;
