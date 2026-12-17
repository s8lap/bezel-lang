//! case: s7_5_8502
//! doc: spec
//! section: 7.5
//! title: a null-conditional call on a null nullable enum receiver does not perform the access
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5
//! expect: run
//! stdout: -1
//! issue: 10745
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip.
module Conf;
public enum E
  A, B;
  public method Idx(): int => int(this);
end E;

public class Program
  public static method Main()
    var e: E? := null;
    var a := e?.Idx();
    Console.WriteLine(a ?? -1);
  end Main;
end Program;
