//! case: s9_5_9909
//! doc: spec
//! section: 9.5
//! title: a with over an int-typed parameter is a compile error
//! rule: The source expression must be **record-typed**
//! cites: 9.5, 5.1
//! expect: reject
//! diagnostic: record
//! notes: Harvested from the #9466 review (r43-rev-m189-9466, probe r_param). The diagnostic wording is
//!   reported, not gated.
module Conf;

import System;

public class Program
  public static method F(x: int): int
    var y := x with(X := 2);
    return 1;
  end F;
  public static method Main(): int
    return F(1);
  end Main;
end Program;
