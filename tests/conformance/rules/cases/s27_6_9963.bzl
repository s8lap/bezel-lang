//! case: s27_6_9963
//! doc: spec
//! section: 27.6
//! title: `?.` method reference at an assignment and at a call argument selects by target
//! rule: When the named method (or property) is overloaded, the reference is resolved using the
//!   **target function type** at the use site.
//! cites: 27.6, 7.5
//! expect: run
//! output: 6
//!   100
//! notes: Harvested from the #9614 review (r43-rev-m255-9614, g_positions). Two target-typed positions:
//!   an assignment to a `((int) -> int)?` local selects M(int), g(1) = 6; the call argument to Sink, a
//!   non-overloaded callee whose parameter is `((string) -> int)?`, selects M(string), 100. The `?.`
//!   result is nullable (7.5), so each slot is a nullable function type. The probe's third position, a
//!   `return` of the reference from a method taking the receiver as a parameter, is not taken: a
//!   function-typed return slot is a holder under 28.3 and that rule was not decided here.
module Conf;

public class Hx
  public method M(i: int): int => i + 5;
  public method M(s: string): int => 100;
  public constructor() end constructor;
end Hx;

public class Program
  static method Sink(f: ((string) -> int)?): int
    var g := f!;
    return g("a");
  end Sink;

  public static method Main(): int
    using var h := new Hx();
    var hn: Hx? := h;
    var q: ((int) -> int)? := null;
    q := hn?.M;
    var g := q!;
    Console.WriteLine(g(1));
    Console.WriteLine(Sink(hn?.M));
    return 0;
  end Main;
end Program;
