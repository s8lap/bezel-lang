//! case: s3_2_6106
//! doc: spec
//! section: 3.2
//! title: a record parameter component [2]string returned by value is a copy
//! rule: A **value type** is copied on assignment; each variable holds an independent value.
//! cites: 15.1, 9.7
//! expect: run
//! stdout: n=690
//! notes: Pins output only; the corpus runner has no ASan (#10660 / #10255 family).
module Conf;
public record Q(Tags: [2]string);
public class Program
  public static method GetQ(q: Q): [2]string
    return q.Tags;
  end GetQ;
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var qq := new Q([$"x{k}", "w"]);
      var v := Program.GetQ(qq);
      n := n + v[0].Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
