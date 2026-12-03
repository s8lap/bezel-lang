//! case: s28_11_9933
//! doc: spec
//! section: 28.11
//! title: an indexer-set and two Adds of the same record local each copy it in
//! rule: copies the value in
//! cites: 28.11, 9.7, 28.9
//! expect: run
//! output: 600
//! notes: Harvested from the #10177 review (rev-m118). Trace: keys 1 (set twice, the second set overwrites), 2 and 3, so Count is 3 per pass and
//!     200 passes give 600. Pins the printed value only, not the leak.
module Conf;

public record P(X: int, S: string);

public class Program
  public static method Main()
    var t := 0;
    for var k in 0..<200 do
      var d := new Dictionary<int, P>();
      var a := new P(k, $"x{k}");
      var b := new P(k, $"z{k}");
      d[1] := a;
      d[1] := b;
      d.Add(2, a);
      d.Add(3, a);
      t := t + d.Count;
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
