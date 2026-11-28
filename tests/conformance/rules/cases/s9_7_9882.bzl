//! case: s9_7_9882
//! doc: spec
//! section: 9.7
//! title: a string parameter passed through a middle callee to a keeping callee keeps the stored string
//!   valid
//! rule: do not make the record borrow-bearing because runtime-managed values have unbounded lifetime by
//!   construction
//! cites: 9.7, 28.9
//! expect: run
//! output: 4
//! notes: Harvested from the #9771 review (r43-rev-c242-9771, probe v05_onward_chain). Trace: the last
//!   pass passes "p199", stored by Keep; its Length is 4.
module Conf;

public record RS(s: string, k: int);

public class Sink
  public property KeepR: RS := new RS("", 0);
end Sink;

public class Program
  public static readonly K: Sink := new Sink();

  public static method Keep(r: RS)
    K.KeepR := r;
  end Keep;

  public static method Mid(s: string)
    Keep(new RS(s, 1));
  end Mid;

  public static method Put(s: string)
    Mid(s);
  end Put;

  public static method Main(): int
    var i := 0;
    while i < 200 do
      Put("p" + i.ToString());
      i := i + 1;
    end;
    Console.WriteLine(K.KeepR.s.Length.ToString());
    return 0;
  end Main;
end Program;
