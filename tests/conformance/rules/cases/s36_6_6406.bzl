//! case: s36_6_6406
//! doc: spec
//! section: 36.6
//! title: an iterable return takes a query, an iterator, a literal or an owned local on every path
//! rule: every return path of a non-`async`, non-iterator method or lambda with such a return type must supply a fresh or owned frame
//! cites: 36.4, 36.6, 29.2
//! expect: run
//! output: 6
//!   5
//!   3
//!   6
//!   5
module Conf;

public class Program
  static method Query(source: IEnumerable<int>, all: bool): IEnumerable<int>
    if all then
      return source.Where(lambda(x) => x > 0);
    end;
    return Program.Local(source);
  end Query;

  static method Local(source: IEnumerable<int>): IEnumerable<int>
    var kept := source.Where(lambda(x) => x > 1);
    return kept;
  end Local;

  static method Literal(): owned IEnumerable<int>
    var made: Array<int> := [1, 2];
    return made;
  end Literal;

  static method Each(source: IEnumerable<int>): IEnumerable<int>
    for var x in source do
      yield return x;
    end;
  end Each;

  static method Sum(source: IEnumerable<int>): int
    var sum := 0;
    for var x in source do
      sum := sum + x;
    end;
    return sum;
  end Sum;

  public static method Main()
    using var numbers: Array<int> := [1, 2, 3];
    var all := Program.Query(numbers, true);
    Console.WriteLine(Program.Sum(all));
    var some := Program.Local(numbers);
    Console.WriteLine(Program.Sum(some));
    var literal := Program.Literal();
    Console.WriteLine(Program.Sum(literal));
    var each := Program.Each(numbers);
    Console.WriteLine(Program.Sum(each));
    var make: (Array<int>) -> IEnumerable<int> := lambda(z) => z.Where(lambda(x) => x > 1);
    var made := make(numbers);
    Console.WriteLine(Program.Sum(made));
  end Main;
end Program;
