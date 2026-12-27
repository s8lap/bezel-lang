//! case: s39_4_7988
//! doc: spec
//! section: 39.4
//! title: a query over a copy of a fresh array may not outlive the array that was copied
//! rule: where it carries a borrow of another temporary, read in the same way, as in `new
//!   Bag(new Db()).Where(p)` and `Rows().ToArray().Where(p)`
//! cites: 39.4, 40.2, 15.4
//! expect: reject
//! diagnostic: temporary
//! issue: 11616
module Conf;

public class Program
  static method Rows(): owned Array<Array<int>> => [[1, 2], [3]];

  public static method Main()
    for var r in Rows().ToArray().Where(lambda(r) => r.Count > 1) do
      Console.WriteLine(r.Count);
    end for;
  end Main;
end Program;
