//! case: s2_8_2_8502
//! doc: spec
//! section: 2.8.2
//! title: an imported generic expression-bodied getter that calls a method reads as in one module
//! rule: An external instantiation behaves identically to a same-module instantiation of the same generic at the same arguments.
//! cites: 2.8.2
//! expect: run
//! stdout: 3
//! issue: 10665
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip (multi-module: lib.bzl is the dependency).
module App;
import Lib;
public class Program
  public static method Main()
    using var b: Box<string> := new Box<string>("abc");
    Console.WriteLine(b.PF.Length);
  end Main;
end Program;
