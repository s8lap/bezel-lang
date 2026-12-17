//! case: s2_8_2_8501
//! doc: spec
//! section: 2.8.2
//! title: an imported generic getter passing a sibling getter as an argument behaves as in one module
//! rule: An external instantiation behaves identically to a same-module instantiation of the same generic at the same arguments.
//! cites: 2.8.2, 23.2
//! expect: run
//! stdout: 3
//! issue: 10665
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip (multi-module: lib.bzl is the dependency).
module App;
import Lib;
public class DG<X>: B<X>
  public constructor(v: X)
    base(v);
  end constructor;
  public method I(): X => this.PN;
end DG;
public class Program
  public static method Main()
    using var d := new DG<string>("abc");
    Console.WriteLine(d.I().Length);
  end Main;
end Program;
