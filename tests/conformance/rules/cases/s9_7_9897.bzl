//! case: s9_7_9897
//! doc: spec
//! section: 9.7
//! title: a record stored into an Object field keeps its string
//! rule: Reference-typed fields whose declared types are runtime-managed (`string`, `Type`, function
//!   types) do not make the record borrow-bearing because runtime-managed values have unbounded
//!   lifetime by construction
//! cites: 9.7, 28.9, 8.6
//! expect: run
//! output: 4
//! notes: Harvested from the #9826 review (r43-rev-c255-9826, probe a11_to_object). Main calls Put
//!   200 times with "p" + i; the last call passes "p199" (4 characters). A record is a value
//!   type (9.1), so K.KeepR holds its own copy of RS("p199", 2) and its string stays readable
//!   after Put returns; the program prints 4. Storing the record into the Object field boxes a
//!   copy (8.6), whose payload is fixed at boxing; `as RS` reads it back.
module Conf;

public record RS(s: string, k: int);

public class Sink
  public property KeepR: RS := new RS("", 0);
  public property Obj: Object? := null;
end Sink;

public class Program
  public static readonly K: Sink := new Sink();

  public static method Put(s: string)
    var r := new RS("", 0);
    r := new RS(s, 2);
    K.Obj := r;
  end Put;

  public static method Main(): int
    var i := 0;
    while i < 200 do
      Put("p" + i.ToString());
      i := i + 1;
    end;
    Console.WriteLine((K.Obj as RS)!.s.Length);
    return 0;
  end Main;
end Program;
