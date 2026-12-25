//! case: s38_2_6401
//! doc: spec
//! section: 38.2
//! title: a plain parameter takes the stream without an ownership transfer
//! rule: `owned` may appear on a parameter or return type to mark ownership transfer across method boundaries. When a parameter is `owned`, the caller relinquishes ownership and may not use the argument after the call (K3.3); when a return type is `owned`, the caller receives ownership and is responsible for disposal (K3.2).
//! cites: 38.2, 22.3
//! expect: run
//! stdout: ate
//! notes: r49-m78-11325 corpus-candidates/console_out_plain_parameter_10978.bzl
//!   (the callee's write is a WriteLine, so the first line of standard output
//!   is "ate").  The parameter is not declared `owned`, so no transfer
//!   happens: the caller keeps the process's stream and writes to it again
//!   after the call.

module Conf;
import System;
import System.IO;
public class Sink
  public method Eat(w: TextWriter): int
    w.WriteLine("ate");
    return 0;
  end Eat;
end Sink;
public class Program
  public static method Main(): int
    using var s := new Sink();
    s.Eat(Console.Out);
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
