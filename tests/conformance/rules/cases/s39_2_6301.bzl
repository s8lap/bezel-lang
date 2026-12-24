//! case: s39_2_6301
//! doc: spec
//! section: 39.2
//! title: a borrow used after a consume site is refused at that site
//! rule: A borrow is live at a consume site when some path from the site reaches a later use of it
//! cites: 39.2, 27.6
//! expect: reject
//! diagnostic: is still live
//! notes: r49-10910c corpus-candidates/s39_2_ncref_live_at_consume_builtin.bzl.
//!   The function value `f` is used after the consume of `c`, so a path from the consume site reaches a later use of the borrow it holds.

module Conf;
import System;
import System.Threading;
import System.Text;
import System.Diagnostics;
import System.Collections.Generic;
public class Program
  static method Eat(owned c: CancellationTokenSource) _ := c; end Eat;
  public static method Main(): int
    var c: CancellationTokenSource := new CancellationTokenSource();
    var f := c?.Cancel;
    Program.Eat(move c);
    if f <> null then f(); end if;
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
