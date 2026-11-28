//! case: s9_7_9884
//! doc: spec
//! section: 9.7
//! title: a string? parameter null on half the passes keeps the stored record's string valid on the rest
//! rule: do not make the record borrow-bearing because runtime-managed values have unbounded lifetime by
//!   construction
//! cites: 9.7, 28.9, 7.8
//! expect: run
//! output: 4
//! notes: Harvested from the #9771 review (r43-rev-c242-9771, probe v07_nullable_null). Trace: even i pass
//!   null, odd i pass "p<i>"; the last pass is i = 199 (odd), "p199", Length 4, so the `!` read is
//!   safe and prints 4.
module Conf;

public record RN(ns: string?, k: int);

public class Sink
  public property KeepN: RN := new RN("", 0);
end Sink;

public class Program
  public static readonly K: Sink := new Sink();

  public static method Put(s: string?)
    K.KeepN := new RN(s, 2);
  end Put;

  public static method Main(): int
    var i := 0;
    while i < 200 do
      if i mod 2 = 0 then
        Put(null);
      else
        Put("p" + i.ToString());
      end;
      i := i + 1;
    end;
    Console.WriteLine(K.KeepN.ns!.Length.ToString());
    return 0;
  end Main;
end Program;
