//! case: s19_2_0374
//! doc: spec
//! section: 19.2
//! title: a collection literal is no arm of a case passed as an argument
//! rule: An arm result takes no type from the position of the `case`
//! cites: 19.2, 20, 15.4
//! expect: reject
//! diagnostic: `case`
//! issue: 11171
module Conf;

public class W
end W;

public class Program
  public static method Show(a: Array<int>) => Console.WriteLine(a.Count);
  public static method Run(k: int)
    Show((case k of 1 => [7, 8], _ => [9]));
  end Run;
end Program;
