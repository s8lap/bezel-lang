//! case: s22_6_9924
//! doc: spec
//! section: 22.6
//! title: the null literal is rejected at Array.RemoveAt's non-nullable index parameter
//! rule: it is applicable at every nullable parameter and at no non-nullable one
//! cites: 22.6, 7.3
//! expect: reject
//! diagnostic: non-nullable
//! issue: 2625
module Conf;

public class Program
  public static method Main()
    using var a := new Array<int>();
    a.Add(10);
    a.Add(20);
    a.Add(30);
    a.RemoveAt(null);
  end Main;
end Program;
