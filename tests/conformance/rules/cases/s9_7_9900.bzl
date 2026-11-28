//! case: s9_7_9900
//! doc: spec
//! section: 9.7
//! title: a record local that is only read keeps its string for the read
//! rule: Reference-typed fields whose declared types are runtime-managed (`string`, `Type`, function
//!   types) do not make the record borrow-bearing because runtime-managed values have unbounded
//!   lifetime by construction
//! cites: 9.7, 28.9
//! expect: run
//! output: 690
//! notes: Harvested from the #9826 review (r43-rev-c255-9826, probe a12_bounded_read_only). Put
//!   returns the Length of the record's string, which is 1 + digits(i) (the "p" prefix plus the
//!   digits of i). Over i = 0..199 the digit counts total 10*1 + 90*2 + 100*3 = 490, so the sum
//!   is 490 + 200 = 690.
module Conf;

public record RS(s: string, k: int);

public class Sink
  public property KeepR: RS := new RS("", 0);
  public property Obj: Object? := null;
end Sink;

public class Program
  public static method Put(s: string): int
    var r := new RS("", 0);
    r := new RS(s, 2);
    return r.s.Length;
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
