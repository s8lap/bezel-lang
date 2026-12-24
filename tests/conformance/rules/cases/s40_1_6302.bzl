//! case: s40_1_6302
//! doc: spec
//! section: 40.1
//! title: a captured source declared before the bounding using var is admitted
//! rule: every captured local source is declared before `L` in the same or an enclosing scope
//! cites: 40.1, 27.6
//! expect: run
//! stdout: True
//! notes: r49-10910c corpus-candidates/s40_1_ref_source_declared_before_bound_builtin.bzl.
//!   The bounding object is the `using var r`; the captured local source `b` is declared before it in the same scope, so the registration is admitted, and the cancellation reaches `b`: the first line prints "True".

module Conf;
import System;
import System.Threading;
import System.Text;
import System.Diagnostics;
import System.Collections.Generic;
public class Program
  public static method Main(): int
    using var b := new CancellationTokenSource();
    using var a := new CancellationTokenSource();
    using var r := a.Token.Register(b.Cancel);
    a.Cancel();
    Console.WriteLine(b.IsCancellationRequested);
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
