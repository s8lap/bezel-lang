//! case: s26_5_6601
//! doc: spec
//! section: 26.5
//! title: the members the receiver's type declares resolve
//! rule: If `x`'s declared type (or any base type) declares any
//!   instance member named `Foo` — of any arity, applicability, or
//!   accessibility — instance resolution is committed and
//!   extension blocks are never consulted for that name on that
//!   receiver.
//! cites: 26.5, 8.1
//! expect: run
//! stdout: done
module Conf;
// trace: Stopwatch declares Start, Stop and Reset as instance members, so the instance lookup is committed and each call resolves; the program prints done.
import System.Diagnostics;

public class Program
  public static method Main()
    var sw := Stopwatch.StartNew();
    sw.Start();
    sw.Stop();
    sw.Reset();
    Console.WriteLine("done");
  end Main;
end Program;
