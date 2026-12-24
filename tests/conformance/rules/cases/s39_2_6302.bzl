//! case: s39_2_6302
//! doc: spec
//! section: 39.2
//! title: a borrow rebound before the consume site is not live there
//! rule: A borrow is live at a consume site when some path from the site reaches a later use of it
//! cites: 39.2
//! expect: run
//! stdout: 3
//! notes: r49-10910c corpus-candidates/s39_2_builtin_view_rebound_before_read.bzl.
//!   The view `d` of `c` is set to null before the consume, so no path from the consume site reaches a later use of it and the consume is admitted. `Eat` returns the length of the consumed builder, "3"; the next line prints that `d` is null, "True".

module Conf;
import System;
import System.Threading;
import System.Text;
import System.Diagnostics;
import System.Collections.Generic;
public class Program
  static method Eat(owned c: StringBuilder): int var r := c.ToString().Length; _ := c; return r; end Eat;
  public static method Main(): int
    var c: StringBuilder := new StringBuilder("abc");
    var d: StringBuilder? := c;
    Console.WriteLine(Program.Eat(move c));
    d := null;
    Console.WriteLine(d = null);
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
