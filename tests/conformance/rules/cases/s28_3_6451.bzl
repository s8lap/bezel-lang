//! case: s28_3_6451
//! doc: spec
//! section: 28.3
//! title: a borrowed Array parameter returned as IEnumerable is rejected
//! rule: Returning a borrow (a bare field or property read, a plain parameter,
//!   a captured binding) through an unmarked mint-announcing return is a
//!   compile error (spec 28.3 Calls mint for the mint-announcing families,
//!   clause 6); F returns its plain parameter a.
//! cites: 28.3
//! expect: reject
//! diagnostic: borrow may not be returned
//! issue: 9783
module Conf;
public class Consume
  public static method Total(e: IEnumerable<int>): int
    var s := 0;
    for var x in e do s := s + x; end;
    return s;
  end Total;
  public static method F(a: Array<int>): IEnumerable<int>
    return a;
  end F;
end Consume;
public class Program
  public static method Main(): int
    var s := 0;
    for var i in 0..<300 do
      var arr: Array<int> := [1, 2, 3];
      var u := Consume.F(arr);
      s := s + Consume.Total(u);
    end for;
    Console.WriteLine(s);
    return 0;
  end Main;
end Program;
