//! case: s28_3_8_6005
//! doc: spec
//! section: 28.3.8
//! title: a static method reference stored in a record component is admitted and called
//! rule: a static method reference carries the empty set
//! cites: 27.6, 28.3, 9.1
//! expect: run
//! stdout: 42
//! notes: Harvested from the #10510 review (rev-m181-m182, probe static_method_reference_in_record_component). The
//!   empty-set arm of provenance clause 2: a function-typed record component is a function-typed holder, which
//!   admits a capture-free value.
module Conf;
// trace: Util.Answer is a static method returning 42; the reference Util.Answer has the empty source set (provenance
// clause 2). A record component of function type is a function-typed holder, which admits a capture-free value.
// Build returns the record; Main reads the component into a local and invokes it: 42.

public class Util
  public static method Answer(): int => 42;
end Util;

public record Handler(Run: () -> int);

public class Program
  public static method Build(): Handler
    var h := new Handler(Util.Answer);
    return h;
  end Build;

  public static method Main()
    var h := Build();
    var run := h.Run;
    Console.WriteLine(run());
  end Main;
end Program;
