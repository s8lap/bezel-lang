//! case: s37_3_6405
//! doc: spec
//! section: 37.3
//! title: an ordinary call on the borrowed process stream is not a disposal
//! rule: Explicit disposal — `x.Dispose()`, the `x?.Dispose()` / `x!.Dispose()` spellings, a direct `DisposeAsync()` call in the same three spellings, awaited or not (§37.9), and the discard of a named owned binding (§17.13) — requires a receiver the disposer owns
//! cites: 37.3
//! expect: run
//! stdout: hello
//! notes: r49-m78-11325 corpus-candidates/console_out_write_10978.bzl.
//!   `Console.Out.WriteLine(...)` is a member call, not one of the
//!   explicit-disposal forms §37.3 lists, so the borrowed receiver is no
//!   obstacle to it.

module Conf;
import System;
public class Program
  public static method Main(): int
    Console.Out.WriteLine("hello");
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
