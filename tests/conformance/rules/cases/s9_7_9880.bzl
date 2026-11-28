//! case: s9_7_9880
//! doc: spec
//! section: 9.7
//! title: a by-value string parameter stored by two record constructions keeps both strings valid
//! rule: do not make the record borrow-bearing because runtime-managed values have unbounded lifetime by
//!   construction
//! cites: 9.7, 28.9
//! expect: run
//! output: 8
//! notes: Harvested from the #9771 review (r43-rev-c242-9771, probe v04_twice). Trace: the last pass
//!   passes "p199" (4 characters); both stored records name it, so 4 + 4 = 8.
module Conf;

public record RS(s: string, k: int);
public record RW(r: RS, k: int);

public class Sink
  public property KeepR: RS := new RS("", 0);
  public property KeepW: RW := new RW(new RS("", 0), 0);
end Sink;

public class Program
  public static readonly K: Sink := new Sink();

  public static method Put(s: string)
    K.KeepR := new RS(s, 2);
    K.KeepW := new RW(new RS(s, 3), 1);
  end Put;

  public static method Main(): int
    var i := 0;
    while i < 200 do
      Put("p" + i.ToString());
      i := i + 1;
    end;
    Console.WriteLine((K.KeepR.s.Length + K.KeepW.r.s.Length).ToString());
    return 0;
  end Main;
end Program;
