//! case: s36_6_6403
//! doc: spec
//! section: 36.6
//! title: a parameter that is set after its borrow was put in a record leaves the record with the
//!   first value
//! rule: The provenance of a borrow is the union of its sources over every assignment that
//!   reaches the read
//! cites: 36.6, 39.1
//! expect: run
//! output: 5
module Conf;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -99; end destructor;
end R;
public record Entry(Key: int, Value: R?);

public class Program
  static method Wrap(value: R, count: int): Entry
    var other := new R(9);
    var entry := new Entry(count, value);
    value := other;
    count := value.N;
    return entry;
  end Wrap;
  public static method Main()
    using var five := new R(5);
    Console.WriteLine(Program.Wrap(five, 2).Value!.N);
  end Main;
end Program;
