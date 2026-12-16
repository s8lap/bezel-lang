//! case: s16_1_6105
//! doc: spec
//! section: 16.1
//! title: the null literal is not an endpoint of a range literal
//! rule: any other endpoint by the conversion table — and each endpoint is then a `T`
//! cites: 16.1, 5.1, 7.3
//! expect: reject
//! diagnostic: nullable
//! notes: Pins #9440; admitting twin: the plain-int range case.
module Conf;
public class Program
  public static method Main()
    var a := new Array<int>();
    a.Add(1);
    using var sl := a.Slice(0..null);
    Console.WriteLine(sl.Count);
  end Main;
end Program;
