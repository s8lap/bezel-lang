//! case: s28_3_9_0127
//! doc: spec
//! section: 28.3.9
//! title: under the report mode, a transfer of an element taken out of a slot reports beside a borrow of that slot
//! rule: A slot of a collection or an inline array counts here as a field of the value that holds it, but as no borrow's own field
//! cites: 28.3.12, 28.3.9
//! expect: warn
//! flags: --report-trust-admissions
//! diagnostic: trust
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

public class Program
  static method W(owned q: Q?)
    Console.WriteLine("w");
    q?.Dispose();
  end W;

  public static method Main()
    using var buf := new OwningBuffer<Q>(2);
    buf[0] := new Q();
    var b := buf[0]!;
    var c := move buf[0];
    using var t := Domain.Spawn(W, move c);
    Console.WriteLine(b.N);
  end Main;
end Program;
