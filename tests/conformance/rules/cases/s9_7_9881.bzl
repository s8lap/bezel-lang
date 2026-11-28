//! case: s9_7_9881
//! doc: spec
//! section: 9.7
//! title: one record from a by-value string parameter, stored in two properties, keeps its string valid
//! rule: do not make the record borrow-bearing because runtime-managed values have unbounded lifetime by
//!   construction
//! cites: 9.7, 28.9
//! expect: run
//! output: 8
//! notes: Harvested from the #9771 review (r43-rev-c242-9771, probe v04b_two_holders). Trace: the last
//!   pass passes "p199" (4 characters), held by both properties: 4 + 4 = 8.
module Conf;

public record RS(s: string, k: int);

public class Sink
  public property KeepR: RS := new RS("", 0);
  public property KeepR2: RS := new RS("", 0);
end Sink;

public class Program
  public static readonly K: Sink := new Sink();

  public static method Put(s: string)
    var r := new RS(s, 2);
    K.KeepR := r;
    K.KeepR2 := r;
  end Put;

  public static method Main(): int
    var i := 0;
    while i < 200 do
      Put("p" + i.ToString());
      i := i + 1;
    end;
    Console.WriteLine((K.KeepR.s.Length + K.KeepR2.s.Length).ToString());
    return 0;
  end Main;
end Program;
