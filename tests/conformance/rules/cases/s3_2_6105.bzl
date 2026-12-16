//! case: s3_2_6105
//! doc: spec
//! section: 3.2
//! title: an inline array passed to and returned from a function stays readable at the source
//! rule: A **value type** is copied on assignment; each variable holds an independent value.
//! cites: 15.1, 9.7
//! expect: run
//! stdout: n=890
//! notes: Pins output only; the corpus runner has no ASan (#10660 / #10255 family).
module Conf;
public class Program
  public static method Id(v: [2]string): [2]string
    return v;
  end Id;
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var a: [2]string := [$"x{k}", "w"];
      var v := Program.Id(a);
      n := n + v[0].Length + a[1].Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
