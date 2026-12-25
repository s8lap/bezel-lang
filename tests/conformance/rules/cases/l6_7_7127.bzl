//! case: l6_7_7127
//! doc: stdlib
//! section: 6.7
//! title: the millisecond overload of Delay names its first parameter milliseconds
//! rule: public static method Delay(milliseconds: int, token: CancellationToken := CancellationToken.None): Task;
//!   ... Each supplied argument binds exactly one parameter and each parameter is bound by
//!   at most one supplied argument
//! cites: 6.7, 22.5
//! expect: run
//! stdout: ok
//! issue: 11466
//! notes: Harvested from the #11466 review's corpus-candidates
//!   (l6_7_11466_0003). The stdlib declares the overload as
//!   `Delay(milliseconds: int, token: CancellationToken := ...)`, so the
//!   argument named `milliseconds` binds that parameter and the `token`
//!   parameter keeps its declared default, `CancellationToken.None`. The
//!   corpus's own search for this signature found no row that used it.
module Conf;
import System;
import System.Threading;

public class Program
  public static method Main(): int
    using var t := Task.Delay(milliseconds := 5);
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
