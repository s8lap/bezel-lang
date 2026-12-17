//! case: s16_1_0012
//! doc: spec
//! section: 16.1
//! title: a non-constant long endpoint does not narrow into a declared
//!   Range<int> local
//! rule: The literal is read as a `Range<T>` when every written endpoint
//!   converts to `T` under ... a constant by its value, any other endpoint
//!   by the conversion table ... at a declared `Range<T>` location the
//!   mismatch is the ordinary type error
//! cites: 16.1, 5.1
//! expect: reject
//! diagnostic: not implicitly convertible
module Conf;

public class Program
  public static method Main()
    var l: long := 3;
    var r: Range<int> := l..10;
  end Main;
end Program;
