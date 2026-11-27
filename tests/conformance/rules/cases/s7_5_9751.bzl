//! case: s7_5_9751
//! doc: spec
//! section: 7.5
//! title: a null record receiver of ?. on an instance method yields null, so ?? supplies the fallback
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access. The result type is
//!   always nullable
//! cites: 7.5, 7.7
//! expect: run
//! stdout: 5101
module Conf;

public record Rr(A: int)
  public method M(i: int): int => i + A;
end Rr;

public class Program
  static method G(i: int): int => i + 100;

  public static method Main()
    var tot := 0;
    var rn: Rr? := null;
    var f := rn?.M ?? G;
    tot := tot + f(1);
    var q: ((int) -> int)? := rn?.M;
    if q = null then
      tot := tot + 5000;
    end if;
    Console.WriteLine(tot);
  end Main;
end Program;
