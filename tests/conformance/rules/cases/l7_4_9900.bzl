//! case: l7_4_9900
//! doc: stdlib
//! section: 7.4
//! title: Write, WriteLine and Flush are the members a TextWriter value offers
//! rule: its `Write` members write no terminator
//! cites: 7.4, 2.1
//! expect: run
//! stdout: ab
//! notes: Harvested from the #9323 review (r43-rev-m185-9323, a_tw). Accepting twin of s26_5_9901 (the declared
//!   members, no unknown one). Trace: Write("a") writes no terminator, WriteLine("b") writes b and a line
//!   end, so the first line is ab; WriteLine() then writes a terminator alone.
module Conf;

import System;
import System.IO;

public class Program
  public static method Main()
    var w: TextWriter := Console.Out;
    w.Write("a");
    w.WriteLine("b");
    w.WriteLine();
    w.Flush();
  end Main;
end Program;
