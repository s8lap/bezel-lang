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
// The deliberate over-approximation (§29.11): the same transfer-out shape is
// LIVE at an EXHAUSTING accessor (Last), yet the predicate keys on provenance,
// not on the accessor, so it warns there too and states the fault as certain.
// Do not 'fix' by excluding transferred-out bindings.
//
// RUN: %bezelc -c -o %t.o %s
// RUN: %bezelc -c %s 2>&1 | FileCheck %s
// RUN: %bezelc -c %s 2>&1 | FileCheck --check-prefix=CERTAIN %s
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
  public static method Hand(sink: OwningArray<Probe>): IEnumerable<Probe>
    var i := 0;
    while i < 2 do
      var d := new Probe(i);
      yield return d;
      sink.Add(move d);
      i++;
    end;
  end Hand;

  public static method Main()
    using var sink := new OwningArray<Probe>();
    var r := Hand(sink).Last();
  end Main;
end Program;

// CHECK: :48:{{[0-9]+}}:{{ ?warning: ?}}{{.*}}§29.11
// CERTAIN-NOT: may not survive
