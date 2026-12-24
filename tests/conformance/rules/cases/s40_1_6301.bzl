//! case: s40_1_6301
//! doc: spec
//! section: 40.1
//! title: a captured source declared after the bounding using var is refused
//! rule: every captured local source is declared before `L` in the same or an enclosing scope
//! cites: 40.1, 27.6
//! expect: reject
//! diagnostic: not declared before
//! notes: r49-10910c corpus-candidates/s40_1_ref_source_declared_after_bound_builtin.bzl.
//!   The bounding object is the `using var e`; the captured local source `u` is declared after it, and §27.6's "the instance is captured at formation -- by reference for class- or interface-typed receivers" makes `u.Raise` carry `u`.

module Conf;
import System;
import System.Threading;
import System.Text;
import System.Diagnostics;
import System.Collections.Generic;
public class Program
  public static method Main(): int
    using var e := new EventSource<int>();
    if true then
      using var u := new EventSource<int>();
      e.Add(u.Raise);
    end if;
    e.Raise(3);
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
