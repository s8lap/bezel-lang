//! case: s7_5_9753
//! doc: spec
//! section: 7.5
//! title: a null record receiver whose record has a string payload yields null; the non-null one is called
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access. The result type is
//!   always nullable
//! cites: 7.5, 27.6
//! expect: run
//! stdout: 20006
module Conf;

public record Rs(A: int, S: string)
  public method M(i: int): int => i + A + S.Length;
end Rs;

public class Program
  static method G(i: int): int => i + 100;

  public static method Main()
    var sn: Rs? := null;
    var q3: ((int) -> int)? := sn?.M;
    var tot := 0;
    if q3 = null then
      tot := tot + 20000;
    end if;
    var sm: Rs? := new Rs(3, "ab");
    var f := sm?.M ?? G;
    tot := tot + f(1);
    Console.WriteLine(tot);
  end Main;
end Program;
