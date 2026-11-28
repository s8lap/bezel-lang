//! case: s8_5_9633
//! doc: spec
//! section: 8.5
//! title: ToString on a deserializer called through a captured lambda has a positive length
//! rule: For classes: the type's **qualified name**
//! cites: 8.1, 8.5, 27.5, 28.9
//! expect: run
//! stdout: True
//! issue: 9775
//! notes: Harvested from the #9775 review (r43-rev-c215-9775, probe p6_lambda). The captured d is a borrow of
//!   an owned local that outlives every call of f (27.5, 28.9); each call renders the 8.5 class default,
//!   non-empty, so the sum is positive and prints True.
module Conf;

import System.Serialization;

public class Program
  public static method Main()
    using var d := new JsonDeserializer("1");
    var f := lambda(): int => d.ToString().Length;
    var i := 0;
    var t := 0;
    while i < 200 do
      t := t + f();
      i := i + 1;
    end while;
    Console.WriteLine(t > 0);
  end Main;
end Program;
