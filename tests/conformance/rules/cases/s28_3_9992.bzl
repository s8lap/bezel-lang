//! case: s28_3_9992
//! doc: spec
//! section: 28.3
//! title: a string-minting Select selector is admitted and a partial read is correct
//! rule: A slot whose declared return is a bare type parameter is therefore never mint-announcing at any instantiation
//! cites: 28.3, 29.11
//! expect: run
//! stdout: 15
//! issue: 7170
//! notes: Harvested from the rev-c39 (#7170/#7215) review (probe p02_first_take_break; accepted after the fix-forward). Spec-decided by 28.3 clause 7 (Function-type targets); the expected output is hand-traced, and the leak/UAF half of the fix is not observable by the corpus runner.
module Conf;
// trace: xs = [3, 1, 22], ws = [a200, bb200, a200, ccc]. First of Select("s{x}") is "s3" (2): t = 2. Take(1) yields "s3" (2): t = 4. First element of Select(s + "!") is "a200!" (5): t = 9, then break. Skip(1).First() of Select(s + "?") is "bb200?" (6): t = 15.
import System.Collections.Linq;

public class Program
  public static method Main()
    var xs: Array<int> := [3, 1, 22];
    var ws: Array<string> := ["a200", "bb200", "a200", "ccc"];
    var t := 0;
    var f := xs.Select(lambda(x) => $"s{x}").First();
    t := t + f.Length;
    for var w in xs.Select(lambda(x) => $"s{x}").Take(1) do
      t := t + w.Length;
    end;
    for var w in ws.Select(lambda(s) => s + "!") do
      t := t + w.Length;
      if t > 0 then
        break;
      end;
    end;
    var g := ws.Select(lambda(s) => s + "?").Skip(1).First();
    t := t + g.Length;
    Console.WriteLine(t);
  end Main;
end Program;
