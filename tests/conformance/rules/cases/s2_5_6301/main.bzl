//! case: s2_5_6301
//! doc: spec
//! section: 2.5
//! title: an interface inherited from another module is reached through the imported artifact
//! rule: Dependencies are declared through `import` statements. In the acyclic case the compiler resolves each dependency by reading the imported module's compiled artifact, which embeds the module's interface (§2.8.2).
//! cites: 2.5, 2.8.2, 11.2
//! expect: run
//! stdout: got 7
//! notes: r49-11309-final corpus-candidates/lib_ev_ext.bzl (the dependency is its lib_ev_ext.lib.bzl).
//!   The dependency module `Lib` declares `IMy`, which extends `IEvent<int>`; the compiler resolves the import by reading the imported module's compiled artifact, which embeds the module's interface, so the inherited `Subscribe` is reached through `Lib.IMy`; the first line is "got 7".

module App;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
import Lib;
public class Program
  static method Sub(e: Lib.IMy, src: Lib.Src): ()
    using var s := e.Subscribe(lambda(x) => Console.WriteLine($"got {x}"));
    src.Fire();
  end Sub;
  public static method Main()
    using var src := new Lib.Src();
    Sub(src, src);
    Console.WriteLine("end");
  end Main;
end Program;
