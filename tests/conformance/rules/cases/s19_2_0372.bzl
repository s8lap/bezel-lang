//! case: s19_2_0372
//! doc: spec
//! section: 19.2
//! title: a collection literal is no arm of a case that initializes an Array
//! rule: An arm result takes no type from the position of the `case`
//! cites: 19.2, 20, 15.4
//! expect: reject
//! diagnostic: `case`
//! issue: 11171
module Conf;

public class W
end W;

public class Program
  public static method Run(k: int): int
    var a: Array<int> := (case k of 1 => [1, 2], _ => [3, 4]);
    return a[0];
  end Run;
end Program;
