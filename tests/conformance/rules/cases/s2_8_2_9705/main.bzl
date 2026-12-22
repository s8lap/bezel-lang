//! case: s2_8_2_9705
//! doc: spec
//! section: 2.8.2
//! title: an imported class keeps both overloads of a generic method callable
//! rule: Cross-module use of a public generic is not restricted relative to same-module use.
//! cites: 2.8.2, 22.6
//! expect: run
//! output: 1
//!   2
//!   3
//!   4
//! issue: 10874
//! notes: Multi-module: lib.bzl declares the overloads, main.bzl calls them. Harvested from the
//!   rv-emitter-1 review.
module App;
import Lib;

public class Program
  public static method Main()
    var b: B := new B();
    Console.WriteLine(b.Q<string>("s", 1));
    Console.WriteLine(b.Q<string>("s", "t"));
    Console.WriteLine(B.Z<string>("s", 1));
    Console.WriteLine(B.Z<string>("s", "t"));
  end Main;
end Program;
