//! case: s31_1_6301
//! doc: spec
//! section: 31.1
//! title: a caught exception instance may not escape the arm that caught it
//! rule: Exception instances themselves cannot escape the arm that caught them.
//! cites: 31.1, 27.6
//! expect: reject
//! diagnostic: caught exception
//! notes: r49-10910c corpus-candidates/s31_1_ref_over_caught_exception_escapes_builtin.bzl.
//!   The method reference `e.ToString` binds the caught instance, so the value assigned to `f` carries the exception; the arm is the scope that may not be left.

module Conf;
import System;
import System.Threading;
import System.Text;
import System.Diagnostics;
import System.Collections.Generic;
public class Program
  public static method Main(): int
    var f: () -> string := lambda() => "";
    try
      throw new InvalidOperationException("m");
    catch e: InvalidOperationException =>
      f := e.ToString;
    end;
    Console.WriteLine(f());
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
