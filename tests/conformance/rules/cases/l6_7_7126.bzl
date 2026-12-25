//! case: l6_7_7126
//! doc: stdlib
//! section: 6.7
//! title: the TimeSpan overload of Delay names its first parameter duration
//! rule: public static method Delay(duration: TimeSpan, token: CancellationToken := CancellationToken.None): Task;
//!   ... Each supplied argument binds exactly one parameter and each parameter is bound by
//!   at most one supplied argument
//! cites: 6.7, 22.5
//! expect: run
//! stdout: ok
//! issue: 11466
//! notes: Harvested from the #11466 review's corpus-candidates
//!   (l6_7_11466_0004). The stdlib declares the overload as
//!   `Delay(duration: TimeSpan, token: CancellationToken := ...)`, so the
//!   argument named `duration` binds that parameter and the overload is the
//!   one selected; the `token` parameter keeps its default. The corpus's
//!   own search for this signature found no row that used it.
module Conf;
import System;
import System.Threading;

public class Program
  public static method Main(): int
    var sp := TimeSpan.FromMilliseconds(1);
    using var t := Task.Delay(duration := sp);
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
