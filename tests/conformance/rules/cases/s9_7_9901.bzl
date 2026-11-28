//! case: s9_7_9901
//! doc: spec
//! section: 9.7
//! title: a record local passed to a callee that only reads it keeps its string
//! rule: Reference-typed fields whose declared types are runtime-managed (`string`, `Type`, function
//!   types) do not make the record borrow-bearing because runtime-managed values have unbounded
//!   lifetime by construction
//! cites: 9.7, 28.9
//! expect: run
//! output: 690
//! notes: Harvested from the #9826 review (r43-rev-c255-9826, probe a13_bounded_nonkeeping_callee).
//!   Len reads r.s.Length and keeps nothing; the sum is 690 exactly as for s9_7_9900 (490
//!   digits + 200 prefix characters).
module Conf;

public record RS(s: string, k: int);

public class Sink
  public property KeepR: RS := new RS("", 0);
  public property Obj: Object? := null;
end Sink;

public class Program
  public static method Len(r: RS): int => r.s.Length;

  public static method Put(s: string): int
    var r := new RS("", 0);
    r := new RS(s, 2);
    return Len(r);
  end Put;

  public static method Main(): int
    var i := 0;
    var t := 0;
    while i < 200 do
      t := t + Put("p" + i.ToString());
      i := i + 1;
    end;
    Console.WriteLine(t.ToString());
    return 0;
  end Main;
end Program;
