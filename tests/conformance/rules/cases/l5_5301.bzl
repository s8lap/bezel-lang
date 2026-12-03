//! case: l5_5301
//! doc: stdlib
//! section: 5
//! title: a callback in a returned lazy Select query is retained until the query is enumerated
//! rule: is retained by the returned query value until enumeration, not just for
//!   the duration of the call
//! cites: 28.9
//! expect: run
//! output: 9
//! issue: 10158
//! notes: Once(200): ws = [a200, bb, ccc], Select(f) yields the lengths 4+2+3 = 9.
//!   Leaks the closure cell on the pre-fix base; stdout pins the retained
//!   callback.
module M; import System.Collections.Linq;
public class P
  public static method Make(ws: Array<string>): IEnumerable<int>
    var f: (string) -> int := lambda(s) => s.Length;
    return ws.Select(f);
  end Make;
  public static method Once(k: int): int
    using var ws: Array<string> := ["a" + k.ToString(), "bb", "ccc"];
    var t: int := 0;
    for var x in Make(ws) do t := t + x; end for;
    return t;
  end Once;
  public static method Main(): int
    var r: int := 0;
    for var k in 1 .. 200 do r := Once(k); end for;
    Console.WriteLine(r.ToString());
    return 0;
  end Main;
end P;
