//! case: s12_9_7811
//! doc: spec
//! section: 12.9
//! title: a constraint on the interface's own type parameter is not a position
//! rule: A constraint on the interface's own type parameter is not a position: it is checked
//!   where the interface is instantiated.
//! cites: 12.9
//! expect: accept
//! issue: 11383
module Conf;

public interface IPair<out T, U> where U: T
  method First(): T;
  method Second(): U;
end IPair;
