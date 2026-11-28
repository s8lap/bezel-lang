//! case: s9_7_9888
//! doc: spec
//! section: 9.7
//! title: a string parameter passed on twice by its own caller keeps the stored record's string valid
//! rule: do not make the record borrow-bearing because runtime-managed values have unbounded lifetime by
//!   construction
//! cites: 9.7, 28.9
//! expect: run
//! output: 4
//! notes: Harvested from the #9771 review (r43-rev-c242-9771, probe w08_stored_param_from_caller_param).
//!   Trace: Outer stores the last pass's "p199" twice; Length is 4.
module Conf;

public record RS(s: string, k: int);

public class Sink
  public property KeepR: RS := new RS("", 0);
end Sink;

public class Program
  public static readonly K: Sink := new Sink();

  public static method Put(s: string)
    K.KeepR := new RS(s, 2);
  end Put;

  public static method Outer(s: string)
    Put(s);
    Put(s);
  end Outer;

  public static method Main(): int
    var i := 0;
    while i < 200 do
      Outer("p" + i.ToString());
      i := i + 1;
    end;
    Console.WriteLine(K.KeepR.s.Length.ToString());
    return 0;
  end Main;
end Program;
