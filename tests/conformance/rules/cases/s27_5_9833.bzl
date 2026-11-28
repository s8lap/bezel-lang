//! case: s27_5_9833
//! doc: spec
//! section: 27.5
//! title: an alias of a closure local returned early and the local returned later both stay
//!   valid
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 500
//! notes: Harvested from the #9704 (r43-rev-c175-9704) review (probes c07, c08, c09, c16, c17).
//!   Both paths hand back a closure over n that returns n + 1 (a is another name for r).
//!   Trace: 1 + 2 + 3 + 4 = 10 per four calls, so 500. Measured on the parent of the #9704
//!   fix: same stdout and exit code there, so this row is leak-only on the base (a corpus
//!   run row cannot see a leak) and guards against a double release or early free.
module Conf;
import System;
public class Program
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var a := r;
    if n = 3 then
      return a;
    end if;
    return r;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Use(j mod 4);
      total := total + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
