//! case: s9_4_9921
//! doc: spec
//! section: 9.4
//! title: assigning ReadOnlyArraySpan.Length is rejected: positional-record properties are read-only
//! rule: Properties auto-generated from positional fields are read-only.
//! cites: 9.4, 4.15
//! expect: reject
//! diagnostic: read-only
//! issue: 9271
module Conf;

public class Program
  public static method Main()
    var a: Array<int> := [1, 2, 3];
    var s := a.AsReadOnlySpan();
    s.Length := 1;
  end Main;
end Program;
