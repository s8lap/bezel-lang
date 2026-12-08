//! case: s22_6_5801
//! doc: spec
//! section: 22.6
//! title: a nullable local narrowed non-null infers its non-nullable type and satisfies an interface bound
//! rule: **The argument's static type** is its type at the call
//! cites: 22.6, 14.2, 14.5, 7.4
//! expect: run
//! output: 3
//! notes: Inside `if n <> null` the read of n is narrowed non-null (7.4) and so is of
//!   type int at the call (22.6), which binds T = int (14.5); int conforms
//!   to IComparable<int> (14.2 rule 5), so the bound holds. Q returns 3.
module Conf;
public class Helpers
  public static method Q<T>(x: T): int where T: IComparable<T>
    return 3;
  end Q;
  public static method Get(): int?
    return 4;
  end Get;
end Helpers;
public class Program
  public static method Main(): int
    var n: int? := Helpers.Get();
    if n <> null then
      Console.WriteLine(Helpers.Q(n));
    end;
    return 0;
  end Main;
end Program;
