//! case: s28_1_9503
//! doc: spec
//! section: 28.1
//! title: lambda parameters carry ref, owned and out modifiers matching the target function type
//! rule: a lambda's parameter list carries the same modifiers as the target function type expects
//! cites: 28.1, 27.3
//! expect: run
//! output: 6
//!   7
//!   9
//! issue: 10078
//! notes: Harvested by R44 h09 from the m52a review probe; verdict traced from the cited sentence.
module Conf;
// trace: Apply: f(ref x) with lambda(ref a: int) => a + 1 at n = 5 prints 6. Take: f(move b) with lambda(owned q: Box) => q.V, V = 7, prints 7. Fill: lambda(out z: int) => do z := 9; end assigns the out parameter, so m = 9. Box has no owned field and no destructor, so it is trivial-dispose and needs no discharge.

public class Box
  public V: int;
end Box;
public class P
  private static method Apply(f: (ref int) -> int, ref x: int): int
    return f(ref x);
  end Apply;
  private static method Take(f: (owned Box) -> int, owned b: Box): int
    return f(move b);
  end Take;
  private static method Fill(f: (out int) -> (), out y: int)
    f(out y);
  end Fill;
  public static method Main(): int
    var n := 5;
    Console.WriteLine(Apply(lambda(ref a: int) => a + 1, ref n));
    var b := new Box();
    b.V := 7;
    Console.WriteLine(Take(lambda(owned q: Box) => q.V, move b));
    var m: int := 0;
    Fill(lambda(out z: int) => do z := 9; end, out m);
    Console.WriteLine(m);
    return 0;
  end Main;
end P;
