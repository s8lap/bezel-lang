//! case: s16_1_0010
//! doc: spec
//! section: 16.1
//! title: a constant endpoint that does not fit the declared Range<byte> is
//!   the ordinary type error
//! rule: The literal is read as a `Range<T>` when every written endpoint
//!   converts to `T` under ... at a declared `Range<T>` location the
//!   mismatch is the ordinary type error
//! cites: 16.1, 5.1
//! expect: reject
//! diagnostic: not implicitly convertible
module Conf;

public class Program
  public static method Main()
    var r: Range<byte> := 0..300;
  end Main;
end Program;
