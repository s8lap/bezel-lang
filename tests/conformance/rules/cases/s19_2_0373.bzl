//! case: s19_2_0373
//! doc: spec
//! section: 19.2
//! title: the new() shorthand is no arm of a case
//! rule: An arm result takes no type from the position of the `case`
//! cites: 19.2, 20, 15.4
//! expect: reject
//! diagnostic: `case`
//! issue: 11171
module Conf;

public class W
end W;

public class Program
  public static method Run(k: int): owned W
    return (case k of 1 => new(), _ => new());
  end Run;
end Program;
