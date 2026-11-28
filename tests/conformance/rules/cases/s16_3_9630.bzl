//! case: s16_3_9630
//! doc: spec
//! section: 16.3
//! title: Contains with its one argument is admitted and follows the normative formula
//! rule: `Step` affects membership only through emptiness/direction — `0..10 step 2` contains `3`.
//! cites: 16.3, 9.8
//! expect: run
//! output: True
//!   False
//!   False
//! issue: 9605
//! notes: Harvested from the #9605 review (r43-rev-c216-9605, probe a.bzl Contains). Contains is the one Range
//!   member that takes an argument, so it must stay admitted. Trace by 16.3's formula: 0..10 step 2 is
//!   nonempty and 3 lies in 0..10, Step ignored, so True; 11 is above the extent, False; 0..<10 excludes
//!   v = End, so 10 gives False.
module Conf;

public class Program
  public static method Main()
    var r := 0..10 step 2;
    Console.WriteLine(r.Contains(3));
    Console.WriteLine(r.Contains(11));
    var h := 0..<10;
    Console.WriteLine(h.Contains(10));
  end Main;
end Program;
