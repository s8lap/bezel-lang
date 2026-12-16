//! case: s3_2_6102
//! doc: spec
//! section: 3.2
//! title: both slots of a copied [2]string may be replaced without touching the field
//! rule: A **value type** is copied on assignment; each variable holds an independent value.
//! cites: 15.1, 9.7
//! expect: run
//! stdout: n=2762
//! notes: Pins output only; the corpus runner has no ASan (#10660 / #10255 family).
module Conf;
public class C2(a: string, b: string)
  public Tags: [2]string := [a, b];
  public method Get(): [2]string
    return Tags;
  end Get;
end C2;
public class Program
  public static method Fresh(k: int): string
    return $"z{k}";
  end Fresh;
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var c := new C2($"x{k}", $"y{k}");
      var v := c.Get();
      v[0] := Fresh(k);
      v[1] := Fresh(k + 1);
      n := n + v[0].Length + v[1].Length + c.Tags[0].Length + c.Tags[1].Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
