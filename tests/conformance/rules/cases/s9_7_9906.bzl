//! case: s9_7_9906
//! doc: spec
//! section: 9.7
//! title: a generic method nesting RG<T> inside RWG<T> keeps the string at T = string
//! rule: a field is classified by the type its declaration gives it, after substitution at the
//!   instantiation
//! cites: 9.7, 28.9, 14.1
//! expect: run
//! output: 4
//! notes: Harvested from the #9826 review (r43-rev-c255-9826, probe g08_nested_T). RG<T> at T =
//!   string has a string field after substitution; the last call passes "p199" (4 characters)
//!   and the stored record is a value copy, so the program prints 4. The string is reached
//!   through two record levels.
module Conf;

public record RG<T>(v: T, k: int);
public record RWG<T>(g: RG<T>, k: int);

public class Sink
  public property KeepWG: RWG<string> := new RWG<string>(new RG<string>("", 0), 0);
end Sink;

public class Program
  public static readonly K: Sink := new Sink();

  public static method PutW<T>(v: T): RWG<T> => new RWG<T>(new RG<T>(v, 2), 1);

  public static method Main(): int
    var i := 0;
    while i < 200 do
      K.KeepWG := PutW<string>("p" + i.ToString());
      i := i + 1;
    end;
    Console.WriteLine(K.KeepWG.g.v.Length);
    return 0;
  end Main;
end Program;
