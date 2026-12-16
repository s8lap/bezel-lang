//! case: s26_4_6101
//! doc: spec
//! section: 26.4
//! title: an extension block whose where clause names an undeclared name is refused
//! rule: This is the only implicit type-parameter binding in the language
//! cites: 26.4, 14.2
//! expect: reject
//! diagnostic: unresolved type name
//! notes: Pins #10642; admitting twins: the own-parameter and recursive-head cases. U is bound by
//!   nothing, so the clause names an undeclared type.
module Conf;
public interface IFoo<T> end IFoo;
extension IFoo<T> where U: class
  public method M(): int => 0;
end;
