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
// Aggregate(seed, fold) is a class-element terminal accessor on its RECEIVER
// leg: over an adopting iterator the receiver leg draws the warning (the
// caller-supplied seed leg is sound and is not what warns).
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
  public static method Hold(n: int): IEnumerable<Probe>
    var i := 0;
    while i < n do
      using var p := new Probe(i);
      yield return p;
      i++;
    end;
  end Hold;

  public static method Main()
    using var seed := new Probe(0);
    var r := Hold(3).Aggregate(seed, lambda(acc, p) => p);
  end Main;
end Program;

// CHECK: :46:{{[0-9]+}}:{{ ?warning: ?}}{{.*}}§29.11
// CERTAIN-NOT: may not survive
