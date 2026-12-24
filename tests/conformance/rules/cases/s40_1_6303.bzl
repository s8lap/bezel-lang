//! case: s40_1_6303
//! doc: spec
//! section: 40.1
//! title: a subscription bounded by a using var declared after its captured source is admitted
//! rule: every captured local source is declared before `L` in the same or an enclosing scope
//! cites: 40.1, 27.6
//! expect: run
//! stdout: end
//! notes: r49-10910c corpus-candidates/s40_1_ref_subscription_bounded_in_inner_scope_builtin.bzl.
//!   The bounding object is the `using var s`, declared after the captured local source `u` in the same scope, so the admission holds; the program prints "end".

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
      using var s := e.Subscribe(u.Raise);
    end if;
    e.Raise(1);
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
