//! case: s26_4_6102
//! doc: spec
//! section: 26.4
//! title: an extension block whose where clause names a type in scope is refused
//! rule: This is the only implicit type-parameter binding in the language
//! cites: 26.4, 14.2
//! expect: reject
//! diagnostic: unresolved type name
//! notes: Pins #10642; admitting twin: the head-shadows-type case. Widget is a type, not a type
//!   parameter the head bound.
module Conf;
public class Widget end Widget;
public interface IFoo<T> end IFoo;
extension IFoo<T> where Widget: class
  public method M(): int => 0;
end;
