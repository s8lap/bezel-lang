//! case: s28_3_9993
//! doc: spec
//! section: 28.3
//! title: a string-minting Zip combiner over sources of unequal length is admitted and reads correctly
//! rule: A slot whose declared return is a bare type parameter is therefore never mint-announcing at any instantiation
//! cites: 28.3, 29.11
//! expect: run
//! stdout: 39
//! issue: 7170
//! notes: Harvested from the rev-c39 (#7170/#7215) review (probe p06_zip_unequal; accepted after the fix-forward). Spec-decided by 28.3 clause 7 (Function-type targets); the expected output is hand-traced, and the leak/UAF half of the fix is not observable by the corpus runner.
module Conf;
// trace: xs has 3 elements and ws has 4, so Zip ends after 3 pairs. xs.Zip(ws, b + a.ToString()): "a2003" (5), "bb2001" (6), "a20022" (6) = 17. ws.Zip(xs, $"{b}{a}") gives the same three strings = 17, so 34. The First of that second query is "a2003" (5): 39.
import System.Collections.Linq;

public class Program
  public static method Main()
    var xs: Array<int> := [3, 1, 22];
    var ws: Array<string> := ["a200", "bb200", "a200", "ccc"];
    var t := 0;
    for var z in xs.Zip(ws, lambda(a, b) => b + a.ToString()) do
      t := t + z.Length;
    end;
    for var z in ws.Zip(xs, lambda(b, a) => $"{b}{a}") do
      t := t + z.Length;
    end;
    var zf := ws.Zip(xs, lambda(b, a) => $"{b}{a}").First();
    t := t + zf.Length;
    Console.WriteLine(t);
  end Main;
end Program;
