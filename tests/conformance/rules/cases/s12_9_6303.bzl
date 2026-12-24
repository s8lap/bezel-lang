//! case: s12_9_6303
//! doc: spec
//! section: 12.9
//! title: an out interface may not extend a base that is in
//! rule: `out` requires T to appear only in output positions (return types, read-only property types, `out` parameters). `in` requires T to appear only in input positions. The compiler enforces position constraints. ... The extending interface instantiates the base's variant parameter with its own type parameter, holding the deriving interface's variance.
//! cites: 12.9
//! expect: reject
//! diagnostic: variance cannot honour that position
//! notes: r49-m81-11383 probes/corpus-candidates/probe_11383_v_base_out_to_in.bzl.
//!   The base's `in` parameter is instantiated with the deriving interface's own `out` parameter, so the `in` parameter of `ICon` holds an `out` variance: T would stand in an output position, which `in` does not admit.

module Conf;
public interface ICon<in T>
  method Put(x: T): int;
end ICon;
public interface D<out T>: ICon<T>
end D;
