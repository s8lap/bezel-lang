//! case: s26_4_6103
//! doc: spec
//! section: 26.4
//! title: an extension block whose where clause names the parameter its head binds is admitted
//! rule: In the extended type's argument positions, each bare single-segment non-nullable
//!   identifier introduces a fresh block-level type parameter
//! cites: 26.4, 14.2
//! expect: accept
//! notes: Admitting twin for #10642.
module Conf;
public interface IFoo<T> end IFoo;
extension IFoo<T> where T: class
  public method M(): int => 0;
end;
