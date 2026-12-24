//! case: s12_9_6302
//! doc: spec
//! section: 12.9
//! title: an out interface may extend a base that is also out
//! rule: `out` requires T to appear only in output positions (return types, read-only property types, `out` parameters). ... The compiler enforces position constraints. ... The extending interface instantiates the base's variant parameter with its own type parameter, holding the deriving interface's variance.
//! cites: 12.9
//! expect: accept
//! notes: r49-m81-11383 probes/corpus-candidates/probe_11383_v_base_out_to_out.bzl.
//!   The base's `out` parameter is instantiated with the deriving interface's own `out` parameter, so the `out` parameter of `ICo` holds an `out` variance and T stays in an output position.

module Conf;
public interface ICo<out T>
  method Get(): T;
end ICo;
public interface D<out T>: ICo<T>
end D;
