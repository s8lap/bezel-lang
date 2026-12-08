//! case: s6_6_5601
//! doc: spec
//! section: 6.6
//! title: ??= on a nullable function-typed field assigns only the first time
//! rule: is not a read-modify-write: `x ??= e` assigns `e` only when `x`'s current
//!   value is null
//! cites: 7.7, 28.9
//! expect: run
//! output: 39800
//! issue: 9543
//! notes: A fresh Program has F = null. Get(i): F ??= Mk(i) assigns, F!() = i.
//!   Get(i+1): F is non-null so ??= does nothing, F!() = i. Per i: 2i; sum
//!   39800.
module M;
import System;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public F: (() -> int)?;
  public method Get(n: int): int
    F ??= Mk(n);
    return F!();
  end Get;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      using var p := new Program();
      total := total + p.Get(i) + p.Get(i + 1);
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
