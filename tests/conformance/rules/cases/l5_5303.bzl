//! case: l5_5303
//! doc: stdlib
//! section: 5
//! title: a lazy query keeps the function value it was built from when the local is rebound before enumeration
//! rule: is retained by the returned query value until enumeration, not just for
//!   the duration of the call
//! cites: 28.9
//! expect: run
//! output: 29
//! issue: 10158
//! notes: q holds the first f (Length); the rebinding to Length*10 is not seen by q.
//!   Once(200): 4+2+3 = 9, plus the new f("ab") = 20: 29.
module M; import System.Collections.Linq;
public class P
  public static method Once(k: int): int
    using var ws: Array<string> := ["a" + k.ToString(), "bb", "ccc"];
    var t: int := 0;
    var f: (string) -> int := lambda(s) => s.Length;
    var q := ws.Select(f);
    f := lambda(s) => s.Length * 10;
    for var x in q do t := t + x; end for;
    t := t + f("ab");
    return t;
  end Once;
  public static method Main(): int
    var r: int := 0;
    for var k in 1 .. 200 do r := Once(k); end for;
    Console.WriteLine(r.ToString());
    return 0;
  end Main;
end P;
