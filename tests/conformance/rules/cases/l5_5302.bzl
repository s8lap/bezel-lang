//! case: l5_5302
//! doc: stdlib
//! section: 5
//! title: a capturing callback passed to a lazy Select is retained and still callable afterwards
//! rule: is retained by the returned query value until enumeration, not just for
//!   the duration of the call
//! cites: 28.9
//! expect: run
//! output: 813
//! issue: 10158
//! notes: Once(200): n = 200, lengths 4,2,3 plus 200 each = 609, arr.Count = 3,
//!   f("q") = 1 + 200 = 201: 813.
module M; import System.Collections.Linq;
public class P
  public static method Once(k: int): int
    using var ws: Array<string> := ["a" + k.ToString(), "bb", "ccc"];
    var n: int := k;
    var f: (string) -> int := lambda(s) => s.Length + n;
    var t: int := 0;
    for var x in ws.Select(f) do t := t + x; end for;
    var arr := ws.Select(f).ToArray();
    t := t + arr.Count + f("q");
    return t;
  end Once;
  public static method Main(): int
    var r: int := 0;
    for var k in 1 .. 200 do r := Once(k); end for;
    Console.WriteLine(r.ToString());
    return 0;
  end Main;
end P;
