//! case: s28_11_9934
//! doc: spec
//! section: 28.11
//! title: a record read back out of a Dictionary after its store is a valid value (no dangling copy)
//! rule: copies the value in
//! cites: 28.11, 9.7, 28.9
//! expect: run
//! output: 690
//! notes: Harvested from the #10177 review (rev-m118). Trace: S is "x" plus the digits of k, length 2 for k in 0..9 (10 values = 20), 3 for
//!     10..99 (90 values = 270), 4 for 100..199 (100 values = 400): 690. The copy read out must still hold its string after the dictionary
//!     is gone.
module Conf;

public record P(X: int, S: string);

public class Program
  public static method Main()
    var t := 0;
    var keep := new P(0, "init");
    for var k in 0..<200 do
      var d := new Dictionary<int, P>();
      var a := new P(k, $"x{k}");
      d.Add(k, a);
      keep := d[k];
      t := t + keep.S.Length;
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
