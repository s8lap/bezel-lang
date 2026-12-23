//! case: s9_7_6904
//! doc: spec
//! section: 9.7
//! title: a record built from a Split element and returned as Object stays a record
//! rule: Reference-typed fields whose declared types are runtime-managed (`string`, `Type`,
//!   function types) do not make the record borrow-bearing because runtime-managed values
//!   have unbounded lifetime by construction
//! cites: 9.7, 28.9
//! expect: run
//! stdout: 200
//! notes: A string a record reads from a collection is a runtime-managed value, so the
//!   record outlives the collection and the source it was read from.
module Conf;
record E(Name: string, N: int);
public class Program
  public static method Get(i: int, other: Object?): Object
    var f := $"name{i},{i}".Split(',');
    return new E(f[0], i);
  end Get;
  public static method Main()
    var total := 0;
    for var i in 1..200 do
      var e := Program.Get(i, null);
      total := total + (if e is E then 1 else 0);
    end;
    Console.WriteLine(total);
  end Main;
end Program;
