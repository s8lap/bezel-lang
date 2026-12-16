//! case: s3_2_6103
//! doc: spec
//! section: 3.2
//! title: a copied [2]string element assigned from its sibling leaves the field intact
//! rule: A **value type** is copied on assignment; each variable holds an independent value.
//! cites: 15.1, 9.7
//! expect: run
//! stdout: n=890
//! notes: Pins output only; the corpus runner has no ASan (#10660 / #10255 family).
module Conf;
public class C(a: string)
  public Tags: [2]string := [a, "w"];
  public method Get(): [2]string
    return Tags;
  end Get;
end C;
public class Program
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      var c := new C($"x{k}");
      var v := c.Get();
      v[0] := v[1];
      n := n + v[0].Length + c.Tags[0].Length;
    end;
    Console.WriteLine($"n={n}");
    return 0;
  end Main;
end Program;
