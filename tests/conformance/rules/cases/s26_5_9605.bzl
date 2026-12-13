//! case: s26_5_9605
//! doc: spec
//! section: 26.5
//! title: a declared CancellationTokenSource member wins over an Object extension of the same name
//! rule: If `x`'s declared type (or any base type) *declares* any instance member named `Foo` —
//!   of any arity, applicability, or accessibility — instance resolution is committed and
//!   extension blocks are **never consulted** for that name on that receiver.
//! cites: 26.5
//! expect: run
//! stdout: True
//! notes: Harvested from rev-m77 (rev_m77_c; #10529). The extension Cancel returns 77 and would
//!   not cancel, so a mis-resolved call leaves IsCancellationRequested False.
module Conf;
import System.Threading;
// trace: CancellationTokenSource declares an instance method Cancel (stdlib listing), so instance
//   resolution is committed for the name Cancel and the extension Object.Cancel is never
//   consulted. c.Cancel() runs the declared Cancel, after which IsCancellationRequested is
//   True, printed as True. Were the extension chosen, nothing would cancel and False would
//   print.
public extension Object
  public method Cancel(): int => 77;
end;
public class Program
  public static method Main(): int
    using var c: CancellationTokenSource := new CancellationTokenSource();
    c.Cancel();
    Console.WriteLine(c.IsCancellationRequested);
    return 0;
  end Main;
end Program;
