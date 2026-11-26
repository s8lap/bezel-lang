// milestone step 1 (spec-derived tests first), #3302 (F2): the widened
// terminal-accessor provenance warning (adopt-then-yield), proposal 0112.
// Spec: language spec §29.11 "Multiple enumeration" (terminal-accessor
// provenance warning), §29.2 "Iterator yield ownership" (enumerator-owned
// yields, adopting arm), v0.360.
//
// EXPECTED RED until the warning exists in the compiler (the whole warning is
// unimplemented at r30-c1, #8496; this row additionally needs the widened,
// adopting arm of the predicate). The warning text is not fixed by the spec;
// the row asserts the source LINE of the call, the word `warning`, and the
// `§29.11` citation every diagnostic of this section carries.
//
// Three-valued diagnostic, SOME value: one yield re-borrows a parameter-
// sourced element, one adopts a frame-owned binding. The warning is drawn and
// states the element MAY not survive the call (§29.11: "when yields are mixed
// ... it states that the element may not survive the call").
//
// RUN: %bezelc -c -o %t.o %s
// RUN: %bezelc -c %s 2>&1 | FileCheck %s
module Conf;

class Probe
  public readonly property Id: int;

  public constructor(id: int)
    Id := id;
  end constructor;

  destructor
    Console.WriteLine($"disposed {Id}");
  end destructor;
end Probe;

public class Program
  public static method Mixed(docs: Array<Probe>): IEnumerable<Probe>
    for var d in docs do
      yield return d;
    end;
    using var extra := new Probe(99);
    yield return extra;
  end Mixed;

  public static method Main()
    using var seed := new Probe(1);
    var docs: Array<Probe> := [seed];
    var r := Mixed(docs).First();
  end Main;
end Program;

// CHECK: :46:{{[0-9]+}}:{{ ?warning: ?}}{{.*}}§29.11{{.*}}may not survive
