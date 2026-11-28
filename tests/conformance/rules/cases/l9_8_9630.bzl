//! case: l9_8_9630
//! doc: stdlib
//! section: 9.8
//! title: the six Range properties read on a stepped inclusive range
//! rule: true for `..`, false for `..<`
//! cites: 9.8, 16.3
//! expect: run
//! stdout: 1 10 2 True False False
//! issue: 9605
//! notes: Harvested from the #9605 review (r43-rev-c216-9605, probe a.bzl, the zero-argument-read admits). The
//!   accepting twin of l9_8_9632..9634's rejects: the same six properties read with no argument. Trace:
//!   1..10 step 2 has Start 1, End 10, Step 2; `..` makes the end inclusive (True); neither endpoint is
//!   null so it is not open-ended (False); 1 is not above 10 so it is not empty (False). The nullable
//!   endpoints print their present values.
module Conf;

public class Program
  public static method Main()
    var r := 1..10 step 2;
    Console.WriteLine($"{r.Start} {r.End} {r.Step} {r.IsEndInclusive} {r.IsOpenEnded} {r.IsEmpty}");
  end Main;
end Program;
