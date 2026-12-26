//! case: s30_1_9701
//! doc: spec
//! section: 30.1
//! title: a record over an array literal that a local of the async body owns crosses an await
//! rule: It is admitted across the suspension iff every borrow it carries has a frame-resident source: an owned local
//! cites: 30.1, 15.4
//! expect: run
//! output: 3
module Conf;

public record Ar(V: Array<int>);

public class Program
  static async method Count(): Task<int>
    var xs: Array<int> := [1, 2, 3];
    var a := new Ar(xs);
    await Task.Delay(1);
    return a.V.Count;
  end Count;

  public static method Main()
    Console.WriteLine(Count().Result);
  end Main;
end Program;
