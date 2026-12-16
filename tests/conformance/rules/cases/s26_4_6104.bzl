//! case: s26_4_6104
//! doc: spec
//! section: 26.4
//! title: a block whose head binds T transitively may constrain T
//! rule: The binding rule applies at **any nesting depth** of the extended type's argument
//!   positions
//! cites: 26.4, 14.2
//! expect: accept
//! notes: Admitting twin for #10642 (nested binding depth).
module Conf;
public class Box<T> end Box;
public interface IFoo<T> end IFoo;
extension IFoo<Box<T>> where T: class
  public method M(): int => 0;
end;
