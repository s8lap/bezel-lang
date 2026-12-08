//! case: s22_4_5601
//! doc: spec
//! section: 22.4
//! title: an inline out var delivering a function value into an iterator body is
//!   callable at each yield
//! rule: `out var name` declares a new variable inline.
//! cites: 28.9
//! expect: run
//! output: 40000
//! issue: 9543
//! notes: Gen(n): h := lambda() => 0; FreshN(out h, n) stores Mk(n); yields h() + 1
//!   = n+1 then h() = n. Per i: 2i + 1; sum 40000.
module M;
import System;
public class Program
  public static method FreshN(out x: () -> int, n: int) x := lambda() => n; end FreshN;
  public static method Gen(n: int): IEnumerable<int>

    var h: () -> int := lambda() => 0; FreshN(out h, n);
    yield return h() + 1;
    yield return h();

  end Gen;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do for var v in Gen(i) do sum := sum + v; end for; end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
