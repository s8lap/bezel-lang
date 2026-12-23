//! case: s28_3_0001
//! doc: spec
//! section: 28.3
//! title: a static method with a class return and no parameter is rejected at the declaration
//! rule: The declaration is rejected where no plain parameter can contribute a source, since the
//!   signature would name no one responsible for the result
//! cites: 28.3.6, C.3
//! expect: reject
//! diagnostic: owned
module Conf;

public class Resource
  public constructor()
  end constructor;
end Resource;

public class Picker
  // The body supplies no value on any path, so the rejection is the
  // declaration's alone.
  public static method Pick(): Resource =>
    throw new InvalidOperationException("unreachable");
end Picker;
