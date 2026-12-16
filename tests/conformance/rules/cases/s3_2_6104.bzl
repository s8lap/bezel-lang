//! case: s3_2_6104
//! doc: spec
//! section: 3.2
//! title: a copied [2]R of records may be replaced element-wise without touching the field
//! rule: A **value type** is copied on assignment; each variable holds an independent value.
//! cites: 15.1, 9.7
//! expect: run
//! stdout: n=1380
//! notes: Pins output only; the corpus runner has no ASan (#10660 / #10255 family).
module Conf;
public record R(Tag: string);
public class C(a: string)
  public Rs: [2]R := [new R(a), new R("w")];
  public method GetR(): [2]R
    return Rs;
  end GetR;
end C;
public class Program
  public static method Fresh(k: int): string
    return $"z{k}";
  end Fresh;
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var c := new C($"x{k}");
      var v := c.GetR();
      v[0] := new R(Fresh(k));
      v[1] := new R(Fresh(k + 1));
      n := n + v[0].Tag.Length + c.Rs[0].Tag.Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
