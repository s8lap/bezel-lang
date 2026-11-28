//! case: s9_7_9895
//! doc: spec
//! section: 9.7
//! title: a record local assigned in a case arm and stored to a field afterwards keeps its string
//! rule: Reference-typed fields whose declared types are runtime-managed (`string`, `Type`, function
//!   types) do not make the record borrow-bearing because runtime-managed values have unbounded
//!   lifetime by construction
//! cites: 9.7, 28.9
//! expect: run
//! output: 4
//! notes: Harvested from the #9826 review (r43-rev-c255-9826, probe a07_case_arm). Main calls Put
//!   200 times with "p" + i; the last call passes "p199" (4 characters). A record is a value
//!   type (9.1), so K.KeepR holds its own copy of RS("p199", 2) and its string stays readable
//!   after Put returns; the program prints 4. s.Length is 4 on the last call, so the `_` arm
//!   assigns the record.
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
    case s.Length of
      0 => do r := new RS("z", 0); end,
      _ => do r := new RS(s, 2); end
    end case;
    K.KeepR := r;
  end Put;

  public static method Main(): int
    var i := 0;
    while i < 200 do
      Put("p" + i.ToString());
      i := i + 1;
    end;
    Console.WriteLine(K.KeepR.s.Length);
    return 0;
  end Main;
end Program;
