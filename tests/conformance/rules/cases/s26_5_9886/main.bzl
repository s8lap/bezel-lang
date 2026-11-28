//! case: s26_5_9886
//! doc: spec
//! section: 26.5
//! title: a library-internal interface, class and subclass reach the IEnumerable<int> extensions and Where
//! rule: for extension blocks on `x`'s type, base types, or implemented interfaces
//! cites: 26.5, 14.2, 13.1
//! expect: run
//! output: 2014
//! notes: Harvested from the #9565 review (r43-rev-c239ff-9565, probe x4 (two-module)). Per pass n is i
//!   mod 7 (even i, Src) or i mod 5 (odd i, Sub); the value is Count n + Sum n(n+1)/2 + Where(x >
//!   1).Count max(n-1,0); summed over i in 0..199 the hand model gives 2014.
module M4;
import System;
import L4;

public class Program
  public static method Main(): int
    Console.WriteLine(Api.Run().ToString());
    return 0;
  end Main;
end Program;
