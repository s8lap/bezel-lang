//! case: s12_9_6301
//! doc: spec
//! section: 12.9
//! title: an in interface may extend a base that is also in
//! rule: `in` requires T to appear only in input positions. The compiler enforces position constraints. ... The extending interface instantiates the base's variant parameter with its own type parameter, holding the deriving interface's variance.
//! cites: 12.9
//! expect: accept
//! notes: r49-m81-11383 probes/corpus-candidates/probe_11383_v_base_in_to_in.bzl.
//!   The base's `in` parameter is instantiated with the deriving interface's own `in` parameter, so the `in` parameter of `ICon` holds an `in` variance and T stays in an input position.

module Conf;
public interface ICon<in T>
  method Put(x: T): int;
end ICon;
public interface D<in T>: ICon<T>
end D;
