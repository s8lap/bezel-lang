//! case: s28_3_8_9900
//! doc: spec
//! section: 28.3.8
//! title: a capture-free function value passed directly to a parameter declared Object is admitted
//! rule: "At every set-erasing position a function value with a non-empty source set is rejected,
//!   and a capture-free one is admitted" (§28.3.8, v0.361) — and a set-erasing position is "a
//!   position declared `Object`" (§28.3.8, v0.361).
//! cites: 28.3.8, 28.3, 27.3
//! expect: run
//! stdout: done
//! notes: Harvested from the queued item of the r46-rev-10709 review (the coordinator's
//!   queue-n3-corpus-twin.md). THE SPEC'S VERDICT: the program is ADMITTED — it compiles, runs and
//!   prints `done`. This row is the accepting twin of s28_3_8_9970, which is the capture-bearing
//!   reject at the same position.
//!   THE DECIDING SENTENCE: §28.3.8's *Set-erasing positions* bullet (spec line 7541) "At every
//!   set-erasing position a function value with a non-empty source set is rejected, and a
//!   capture-free one is admitted". `Sink`'s constructor parameter is declared `Object`, so the
//!   position IS a set-erasing position — and the value passed is the lambda literal
//!   `lambda() => 42`, which captures nothing, so its source set is EMPTY and the bullet admits
//!   it.
//!   MEASURED on the staging tip 0e6959780 (bezelc r43-c81a9e5f-890-g0e6959780): compiles, rc=0,
//!   prints `done`.
//!   THE MUTANT: the same program with the closure made CAPTURE-BEARING (`lambda() => d.Val()`
//!   over a local `d`) is REFUSED, rc=1, with the diagnostic naming the set-erasing position — that
//!   program is s28_3_8_9970, the reject row of the pair. So the pair differs in exactly the
//!   capture, and the row does not rest on a spelling the compiler happens to accept.
//!   THE DELETION TEST: the class `D` and the local `d` are gone from this row — with the capture
//!   deleted, the remainder IS this program, which compiles.
module Conf;
// trace: §28.3.8's *Set-erasing positions* bullet (spec line 7541): "At every set-erasing position
// a function value with a non-empty source set is rejected, and a capture-free one is admitted".
// Sink's constructor parameter is declared `Object`, so the position IS a set-erasing position; the
// value passed is the lambda literal `lambda() => 42`, which captures nothing, so its source set
// is empty and the bullet ADMITS it. The program compiles, runs and prints done.
public class Sink
  public constructor(o: Object)
  end constructor;
end Sink;
public class Program
  public static method Main(): int
    using var s := new Sink(lambda() => 42);
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
