//! case: s27_5_9593
//! doc: spec
//! section: 27.5
//! title: a closure local declared in a loop body and skipped by continue keeps its own value on every pass
//! rule: The same holds for every local declared inside a loop's body, a `const` included: each execution of its
//!   declaration binds a fresh variable
//! cites: 28.9
//! expect: run
//! stdout: 46350
//! issue: 9740
//! notes: Harvested from the #9747 review (r43-rev-c206-9747, probe c1_loop_decl). The closure local r is declared
//!   in the loop body; on the iteration where i = n the body continues before w captures r. Hand trace, w() = r()
//!   + 100 = n + i + 100: n = 0: i = 0 adds 1, i = 1 adds 101, i = 2 adds 102, 204; n = 1: 101 + 1 + 103 = 205; n
//!   = 2: 102 + 103 + 1 = 206; n = 3 never equals i: 103 + 104 + 105 = 312. 204 + 205 + 206 + 312 = 927 per cycle
//!   of 4, 50 cycles: 46350. Output-only row: the base prints the same value, since the defect is a leak of the
//!   closure object that the corpus runner cannot see (it has no sanitizer leg); the row pins that the path runs
//!   and the captured values stay intact.
module Conf;

public class Program
  public static method Use(n: int): () -> int
    var x := 0;
    for var i in 0 ..< 3 do
      var r := lambda() => n + i;
      if i = n then
        x := x + 1;
        continue;
      end if;
      var w := lambda() => r() + 100;
      x := x + w();
    end for;
    return lambda() => x;
  end Use;

  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Use(j mod 4);
      total := total + f();
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
