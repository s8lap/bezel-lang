//! case: s28_7_0030
//! doc: spec
//! section: 28.7
//! title: the disposal of an owner does not end the values below it
//! rule: The disposal of an owner does not end the sources that lie below it, since its destructor may have moved those values out
//! cites: 28.7, 28.3.9, 28.3.12
//! expect: quiet
//! issue: 7434
module Conf;

public sealed class Q
  public N: int := 1;
end Q;

public sealed class R
  public owned f: Q? := new Q();
  public property F: Q => f!;
  public method Take(): owned Q? => move f;
end R;

public sealed class Outer
  public owned g: R? := new R();
end Outer;

public class Program
  public static method Run()
    using var o := new Outer();
    var b := o.g!.f!;
    var c := move o.g;
    c?.Dispose();
    Console.WriteLine(b.N);
  end Run;
end Program;
