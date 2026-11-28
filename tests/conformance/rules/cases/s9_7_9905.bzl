//! case: s9_7_9905
//! doc: spec
//! section: 9.7
//! title: a generic method storing its parameter twice into RG2<T> keeps both strings at T = string
//! rule: a field is classified by the type its declaration gives it, after substitution at the
//!   instantiation
//! cites: 9.7, 28.9, 14.1
//! expect: run
//! output: 8
//! notes: Harvested from the #9826 review (r43-rev-c255-9826, probe g07_two_uses_same_T). The last
//!   call passes "p199"; both fields name it, so 4 + 4 = 8.
module Conf;

public record RG2<T>(a: T, b: T);

public class Sink
  public property KeepG2: RG2<string> := new RG2<string>("", "");
end Sink;

public class Program
  public static readonly K: Sink := new Sink();

  public static method Put2<T>(v: T): RG2<T> => new RG2<T>(v, v);

  public static method Main(): int
    var i := 0;
    while i < 200 do
      K.KeepG2 := Put2<string>("p" + i.ToString());
      i := i + 1;
    end;
    Console.WriteLine(K.KeepG2.a.Length + K.KeepG2.b.Length);
    return 0;
  end Main;
end Program;
