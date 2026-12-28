//! case: s39_4_7980
//! doc: spec
//! section: 39.4
//! title: a query over an array of arrays that a call returns may not be returned
//! rule: A result that holds a collection or an object, directly or through a query, may not
//!   leave the body where its elements are of a class or interface type that is not
//!   runtime-managed
//! cites: 39.4, 15.4
//! expect: reject
//! diagnostic: query
//! issue: 11616
module Conf;

public class Program
  static method Rows(): owned Array<Array<int>> => [[1, 2], [3]];

  static method Kept(): IEnumerable<Array<int>> => Rows().Where(lambda(r) => r.Count > 1);

  public static method Main()
    using var q := Kept();
    Console.WriteLine(q.Count());
  end Main;
end Program;
