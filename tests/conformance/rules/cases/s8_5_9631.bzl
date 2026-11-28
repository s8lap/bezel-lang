//! case: s8_5_9631
//! doc: spec
//! section: 8.5
//! title: ToString on a JsonDeserializer used as an argument-position operand has a positive length
//! rule: For classes: the type's **qualified name**
//! cites: 8.1, 8.5, 28.9
//! expect: run
//! stdout: True
//! issue: 9775
//! notes: Harvested from the #9775 review (r43-rev-c215-9775, probe p2_tostring_arg). The ToString result is
//!   consumed directly as an operand, never bound. The class default is a non-empty qualified name (8.5),
//!   so the 200-pass sum is positive and `n > 0` renders True (bool renders True or False, 8.5).
module Conf;

import System.Serialization;

public class Program
  public static method Main()
    var i := 0;
    var n := 0;
    while i < 200 do
      using var d := new JsonDeserializer("1");
      n := n + d.ToString().Length;
      i := i + 1;
    end while;
    Console.WriteLine(n > 0);
  end Main;
end Program;
