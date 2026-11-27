//! case: s7_5_9752
//! doc: spec
//! section: 7.5
//! title: a null interface-typed receiver of ?. on a method yields null, so ?? supplies the fallback
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access. The result type is
//!   always nullable
//! cites: 7.5, 27.6
//! expect: run
//! stdout: 7102
module Conf;

public interface IH
  method M(i: int): int;
end IH;

public record Rr(A: int): IH
  public method M(i: int): int => i + A;
end Rr;

public class Program
  static method G(i: int): int => i + 100;

  public static method Main()
    var tot := 0;
    var hn: IH? := null;
    var f2 := hn?.M ?? G;
    tot := tot + f2(2);
    var q2: ((int) -> int)? := hn?.M;
    if q2 = null then
      tot := tot + 7000;
    end if;
    Console.WriteLine(tot);
  end Main;
end Program;
