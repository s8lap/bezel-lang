//! case: s16_1_6104
//! doc: spec
//! section: 16.1
//! title: an un-narrowed int? is not admissible as a range literal endpoint
//! rule: any other endpoint by the conversion table — and each endpoint is then a `T`
//! cites: 16.1, 5.1, 7.3
//! expect: reject
//! diagnostic: nullable
//! notes: Pins #9440; admitting twins: the plain-int and narrowed cases.
module Conf;
public class Program
  public static method Main()
    var n: int? := null;
    var a := new Array<int>();
    a.Add(1);
    using var sl := a.Slice(0..n);
    Console.WriteLine(sl.Count);
  end Main;
end Program;
