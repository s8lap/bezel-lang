//! case: s37_4_6401
//! doc: spec
//! section: 37.4
//! title: a using var over a borrow disposes nothing at scope end
//! rule: the `using var` does not assume a disposal obligation ... at scope end, no `Dispose()` is called, because the value is not owned by this scope
//! cites: 37.4, 37.3
//! expect: run
//! stdout: hello
//! notes: r49-m78-11325 corpus-candidates/console_out_using_var_10978.bzl.
//!   `Console.Out` is a property read, so it is a borrow (§37.3), and the
//!   `using var` over it assumes no disposal obligation.  The write after
//!   the block is the observation: had the binding assumed the obligation,
//!   the process's own stream would have been disposed at the block's end
//!   and this write would not have reached the output.

module Conf;
import System;
public class Program
  public static method Main(): int
    do
      using var w := Console.Out;
      w.WriteLine("hello");
    end;
    Console.Out.WriteLine("end");
    return 0;
  end Main;
end Program;
