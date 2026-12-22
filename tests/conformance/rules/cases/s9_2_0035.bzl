//! case: s9_2_0035
//! doc: spec
//! section: 9.2
//! title: new R() runs every initializer of a body record and default(R) runs none
//! rule: A body record that declares no constructor and no positional fields is
//!   constructed by `new R()` ... exactly when each of its instance fields and auto-properties carries an initializer
//! cites: 9.2, 22.8, 17.11
//! expect: run
//! stdout: 3 5 0 0
//! issue: 10300
module Conf;

public record Limits
  public readonly property Retries: int := 3;
  public Extra: int := 5;
end Limits;

public class Program
  public static method Main()
    var a := new Limits();
    var b := default(Limits);
    Console.WriteLine($"{a.Retries} {a.Extra} {b.Retries} {b.Extra}");
  end Main;
end Program;
