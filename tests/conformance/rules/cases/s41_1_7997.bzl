//! case: s41_1_7997
//! doc: spec
//! section: 41.1
//! title: the elements of a fresh array of Object may not be kept
//! rule: the element, key or value type, nullable or not, is an interface or a trivial-dispose
//!   class (§37.8), `Object` included
//! cites: 41.1, 15.4
//! expect: reject
//! diagnostic: temporary
//! issue: 11624
module Conf;

public class Program
  static method Things(): owned Array<Object> => [new Object()];

  public static method Main()
    using var a := Things().ToArray();
    Console.WriteLine(a.Count);
  end Main;
end Program;
