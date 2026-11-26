//! case: s9_5_9910
//! doc: spec
//! section: 9.5
//! title: a with over an integer literal is a compile error
//! rule: The source expression must be **record-typed**
//! cites: 9.5, 5.1
//! expect: reject
//! diagnostic: record
//! notes: Harvested from the #9466 review (r43-rev-m189-9466, probe r_literal). The diagnostic wording is
//!   reported, not gated.
module Conf;

import System;

public class Program
  public static method Main(): int
    var m := 5 with(X := 1);
    return 0;
  end Main;
end Program;
