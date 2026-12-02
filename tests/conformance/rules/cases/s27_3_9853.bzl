//! case: s27_3_9853
//! doc: spec
//! section: 27.3
//! title: a nested lambda whose innermost body is a string at an int return slot is rejected
//! rule: its inferred return type must equal the target's return slot or implicitly convert to it
//! cites: 27.3, 5.1
//! expect: reject
//! diagnostic: not implicitly convertible
//! issue: 10094
//! notes: Harvested by R44 h09 from the m62c review probe; verdict traced from the cited sentence.
module Conf;
// trace: The target () -> () -> int fixes the innermost return slot as int; the innermost lambda's body is the string "s", which neither equals int nor converts to it (5.1). The lambda is a compile error at that position.

public class Program
  public static method Main()
    var x: () -> () -> int := lambda() => lambda() => "s";
  end Main;
end Program;
