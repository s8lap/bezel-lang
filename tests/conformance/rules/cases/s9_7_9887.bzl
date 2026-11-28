//! case: s9_7_9887
//! doc: spec
//! section: 9.7
//! title: a store inside a lambda capturing the string parameter keeps the stored record's string valid
//! rule: do not make the record borrow-bearing because runtime-managed values have unbounded lifetime by
//!   construction
//! cites: 9.7, 28.9, 27.5
//! expect: run
//! output: 4
//! notes: Harvested from the #9771 review (r43-rev-c242-9771, probe w01_lambda_captured_param). Trace: the
//!   lambda stores a record naming the captured parameter; the last pass passes "p199", Length 4.
module Conf;

public record RS(s: string, k: int);

public class Sink
  public property KeepR: RS := new RS("", 0);
end Sink;

public class Program
  public static readonly K: Sink := new Sink();

  public static method Put(s: string)
    var f := lambda() => do K.KeepR := new RS(s, 2); end;
    f();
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
