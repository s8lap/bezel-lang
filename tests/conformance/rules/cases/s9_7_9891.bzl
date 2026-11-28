//! case: s9_7_9891
//! doc: spec
//! section: 9.7
//! title: a string read from a record local built from a string parameter and stored in a property
//!   (control)
//! rule: do not make the record borrow-bearing because runtime-managed values have unbounded lifetime by
//!   construction
//! cites: 9.7, 28.9
//! expect: run
//! output: 4
//! notes: Harvested from the #9771 review (r43-rev-c242-9771, probe
//!   v18_using_like_local_read_then_store_field). Control (green before the fix too). Trace: the last
//!   pass passes "p199"; Length 4.
module Conf;

public record RS(s: string, k: int);

public class Sink
  public property Str: string := "";
end Sink;

public class Program
  public static readonly K: Sink := new Sink();

  public static method Put(s: string)
    var r := new RS(s, 2);
    K.Str := r.s;
  end Put;

  public static method Main(): int
    var i := 0;
    while i < 200 do
      Put("p" + i.ToString());
      i := i + 1;
    end;
    Console.WriteLine(K.Str.Length.ToString());
    return 0;
  end Main;
end Program;
