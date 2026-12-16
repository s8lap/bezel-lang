//! case: s2_7_9912
//! doc: spec
//! section: 2.7
//! title: module Domain with import System.Threading reaches the imported Domain.Spawn
//! rule: then unambiguous imported bare names (per §2.2's collision rule)
//! cites: 2.7, 2.2
//! expect: run
//! stdout: domain-spawn-ok
//! issue: 10720
//! notes: Admitting twin of s2_7_9911: the explicit import makes Domain an imported
//!   bare name found by rule 1.
module Domain;
import System.Threading;
public class Program
  public static method Main(): int
    var t := Domain.Spawn(lambda() => 1);
    Console.WriteLine("domain-spawn-ok");
    return 0;
  end Main;
end Program;
