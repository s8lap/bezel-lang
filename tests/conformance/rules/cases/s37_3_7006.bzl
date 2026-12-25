//! case: s37_3_7006
//! doc: spec
//! section: 37.3
//! title: an `owned` call result may be disposed
//! rule: `Dispose()` or a direct `DisposeAsync()` call through a borrow is a compile
//!   error. ... a getter or other non-`owned` call result (a `Task`-family call result is
//!   an owned temporary — §36.4 — and is not in this list)
//! cites: 37.3, 36.4
//! expect: run
//! output: disposed
//! notes: Harvested from the #11437 review's corpus-candidates
//!   (s37_3_11437_owned_return_dispose). The borrow-receiver list names the
//!   positions a disposal may not reach; a call result declared `owned` is a
//!   fresh owned value and is not among them, so the caller owns it and may
//!   dispose it. The refusing twins are s37_3_7001 and s37_3_7002.
module Conf;
import System;
import System.Threading.Tasks;
public class Bx
  public static method Make(): owned Task
    return Task.Delay(0);
  end Make;
end Bx;
public class Program
  public static method Main(): int
    Bx.Make().Dispose();
    Console.WriteLine("disposed");
    return 0;
  end Main;
end Program;
