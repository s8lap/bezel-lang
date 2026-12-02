//! case: s28_3_9994
//! doc: spec
//! section: 28.3
//! title: a string-minting Min/Max selector is admitted and the winner reads correctly
//! rule: A slot whose declared return is a bare type parameter is therefore never mint-announcing at any instantiation
//! cites: 28.3, 29.11
//! expect: run
//! stdout: 17
//! issue: 7170
//! notes: Harvested from the rev-c39 (#7170/#7215) review (probe p10_minmax_variants; accepted after the fix-forward). Spec-decided by 28.3 clause 7 (Function-type targets); the expected output is hand-traced, and the leak/UAF half of the fix is not observable by the corpus runner. The string order is ordinal (4.6).
module Conf;
// trace: ws = [a200, bb200, a200, ccc]. Max(s + "m") is the largest of a200m, bb200m, a200m, cccm = "cccm" (4). Min($"<{s}>") is the smallest of <a200>, <bb200>, <a200>, <ccc> = "<a200>" (6). t = 10. Max(s => s) is "ccc" (3): 13. Max(Bang) is the largest of a200!, bb200!, a200!, ccc! = "ccc!" (4): 17.
import System.Collections.Linq;

public class Program
  public static method Bang(s: string): string => s + "!";

  public static method Main()
    var ws: Array<string> := ["a200", "bb200", "a200", "ccc"];
    var mx := ws.Max(lambda(s) => s + "m");
    var mn := ws.Min(lambda(s) => $"<{s}>");
    var t := mx.Length + mn.Length;
    t := t + ws.Max(lambda(s) => s).Length + ws.Max(Bang).Length;
    Console.WriteLine(t);
  end Main;
end Program;
