//! case: s9_7_9883
//! doc: spec
//! section: 9.7
//! title: a choice case and a record built from the same string parameter, both stored, keep the string
//!   valid
//! rule: do not make the record borrow-bearing because runtime-managed values have unbounded lifetime by
//!   construction
//! cites: 9.7, 28.9, 35.3
//! expect: run
//! output: 4
//!   4
//! notes: Harvested from the #9771 review (r43-rev-c242-9771, probe v06_choice_next). Trace: the last pass
//!   passes "p199"; the record's string has Length 4, and the stored Named case's payload has Length
//!   4, printed on the second line.
module Conf;

public choice Shape
  Circle(r: int),
  Named(n: string);
end Shape;

public record RS(s: string, k: int);

public class Sink
  public property KeepR: RS := new RS("", 0);
  public KeepS: Shape := Shape.Circle(0);
end Sink;

public class Program
  public static readonly K: Sink := new Sink();

  public static method Put(s: string)
    K.KeepS := Shape.Named(s);
    K.KeepR := new RS(s, 2);
  end Put;

  public static method Main(): int
    var i := 0;
    while i < 200 do
      Put("p" + i.ToString());
      i := i + 1;
    end;
    Console.WriteLine(K.KeepR.s.Length.ToString());
    case K.KeepS of
      Named(var n) => Console.WriteLine(n.Length.ToString()),
      Circle(var r) => Console.WriteLine(r.ToString())
    end case;
    return 0;
  end Main;
end Program;
